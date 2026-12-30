#include "FarmLogger.h"
#include "FarmPageTemplate.h"

#include <shellapi.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>

#include <GWCA/Constants/Constants.h>
#include <GWCA/Context/MapContext.h>
#include <GWCA/GameEntities/Agent.h>
#include <GWCA/GameEntities/Map.h>
#include <GWCA/GameEntities/Pathing.h>
#include <GWCA/GameEntities/NPC.h>
#include <GWCA/GameEntities/Player.h>
#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/ChatMgr.h>
#include <GWCA/Managers/ItemMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/PartyMgr.h>
#include <GWCA/Managers/PlayerMgr.h>
#include <GWCA/Managers/StoCMgr.h>
#include <GWCA/Managers/UIMgr.h>
#include <GWCA/Packets/StoC.h>

#include <Timer.h>

namespace {
    constexpr uint32_t AGENT_STATE_DEAD = 16;
    // ItemUpdateOwner can land after AgentAdd, so drops wait a moment before their owner is read.
    constexpr clock_t MIN_PENDING_MS = 1500;
    constexpr clock_t MAX_PENDING_MS = 5000;
    constexpr clock_t TERMINATE_DECODE_TIMEOUT_MS = 5000;
    constexpr size_t MAX_RECENT_EVENTS = 500;
    constexpr size_t MAX_RECENT_KILLS = 200;
    constexpr clock_t CSV_RETRY_MS = 2000;

    // Toolbox's own Favor Tracker already polls /favor every 30s; only poll ourselves when it is off.
    constexpr clock_t FAVOR_STALE_MS = 60000;
    constexpr clock_t FAVOR_REPLY_WINDOW_MS = 3000;

    constexpr uint32_t MOD_REQUIREMENT = 0x2798;
    constexpr uint32_t MOD_DAMAGE = 0xa7a8;
    constexpr uint32_t MOD_DAMAGE_TYPE = 0x24b8;

    constexpr clock_t DROP_MESSAGE_MATCH_WINDOW_MS = 3000;
    constexpr clock_t DROP_MESSAGE_TTL_MS = 5000;
    constexpr clock_t KILL_LOOKBACK_MS = 15000;

    // Fallback when no chest chat message matched the item: chest loot spawns right next to the chest.
    constexpr float CHEST_DROP_RADIUS = 400.f;
    constexpr clock_t CHEST_INTERACT_WINDOW_MS = 5000;

    constexpr wchar_t MSG_FOE_DROPS = 0x7F0;
    constexpr wchar_t MSG_FOE_DROPS_RESERVED = 0x7F1;
    constexpr wchar_t MSG_CHEST_REVEALS = 0x7ED;
    constexpr wchar_t ARG_FIRST = 0x10A;
    constexpr wchar_t ARG_SECOND = 0x10B;
    constexpr wchar_t ARG_PLAYER_NUMBER = 0x10F;
    constexpr wchar_t ARG_LITERAL = 0x107;
    constexpr wchar_t ARG_END = 0x1;
    constexpr wchar_t PLAYER_NAME_TOKEN = 0xBA9;

    enum DecodeSlot : uintptr_t {
        DecodeName,
        DecodeInfo,
        DecodeKiller,
        DecodeDropper,
        DecodeMapName,
        DecodeChatItem,
        DecodeChatDropper,
        DecodeChatChest,
        DecodeGuessName,
    };
    constexpr uintptr_t DECODE_SLOT_BITS = 4;

    constexpr float LEAVE_PORTAL_RANGE = 1500.f;
    constexpr float ARRIVE_PORTAL_RANGE = 2500.f;
    constexpr int SAME_PORTAL_RANGE = 300;
    constexpr int SPAWN_ENTRANCE_RANGE = 1500;
    constexpr int EXITS_LOCK_ATTEMPTS = 5;
    constexpr DWORD EXITS_LOCK_WAIT_MS = 5;
    constexpr clock_t EXITS_RELOAD_MS = 2000;
    constexpr size_t EXIT_NAME_SIZE = 96;
    constexpr long long SAME_RUN_SECONDS = 15;

    constexpr float GAME_UNITS_PER_WORLD_MAP_UNIT = 96.f;
    constexpr float MAX_TOWN_ICON_DISTANCE = 100.f;
    constexpr float MAX_OUTSIDE_AREA_DISTANCE = 80.f;
    constexpr float SAME_SCORE_MARGIN = 2.f;

    struct WorldRect {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };

    WorldRect WorldMapBounds(const GW::AreaInfo& info)
    {
        const auto* b = info.icon_start_x ? &info.icon_start_x : &info.icon_start_x_dupe;
        return {static_cast<float>(b[0]), static_cast<float>(b[1]), static_cast<float>(b[2]), static_cast<float>(b[3])};
    }

    bool IsTown(const GW::AreaInfo& info)
    {
        using GW::RegionType;
        return info.type == RegionType::Outpost || info.type == RegionType::City || info.type == RegionType::MissionOutpost || info.type == RegionType::Marketplace;
    }

    bool CanLeadTo(const GW::AreaInfo& info)
    {
        constexpr uint32_t off_world_map_flag = 0x20, bogus_flags = 0x5000000, debug_flag = 0x80000000;
        if (info.flags & off_world_map_flag || (info.flags & bogus_flags) == bogus_flags || info.flags & debug_flag) {
            return false;
        }
        return IsTown(info) || info.type == GW::RegionType::ExplorableZone;
    }

    struct AreaScore {
        bool inside = false;
        float distance = FLT_MAX;
    };

    // A box holding the portal beats any box beside it; among each kind the nearest edge wins.
    AreaScore ScoreArea(const GW::AreaInfo& info, const float x, const float y)
    {
        const auto r = WorldMapBounds(info);
        if (r.x1 - r.x0 < 1.f || r.y1 - r.y0 < 1.f) {
            return {};
        }
        const auto outside = std::hypot(std::max({r.x0 - x, 0.f, x - r.x1}), std::max({r.y0 - y, 0.f, y - r.y1}));
        if (outside > MAX_OUTSIDE_AREA_DISTANCE) {
            return {};
        }
        if (outside > 0.f) {
            return {false, outside};
        }
        return {true, std::min({x - r.x0, r.x1 - x, y - r.y0, r.y1 - y})};
    }

    // The leading "sep=" line makes Excel split columns on double-click whatever the reader's Windows locale.
    // No UTF-8 BOM: Excel shows the "sep=" line as data when both are present.
    // run_id is the time the map was entered: every drop of one visit to the map has the same one.
    constexpr const char* CSV_HEADER =
        "date;time;map_id;map_name;mode;party_players;party_heroes;party_henchmen;source;favor;name;quantity;value;rarity;assigned_to;dropped_by;reserved_for;"
        "foe_agent_id;foe_name;foe_level;foe_model;foe_primary;foe_secondary;foe_boss;foe_x;foe_y;killed_by;"
        "item_id;model_id;model_file_id;item_type;profession;req_value;req_attribute;damage_min;damage_max;damage_type;"
        "identified;stackable;inscribable;dye;interaction;item_formula;raw_mods;run_id";

    FarmLogger* g_instance = nullptr;
    GW::HookEntry OnAgentState_Entry;
    GW::HookEntry OnAgentAdd_Entry;
    GW::HookEntry OnItemUpdateOwner_Entry;
    GW::HookEntry OnItemReuseId_Entry;
    GW::HookEntry OnMapLoad_Entry;
    GW::HookEntry OnGenericModifier_Entry;
    GW::HookEntry OnChat_Entry;
    GW::HookEntry OnWorldAction_Entry;

    void OnAgentState(GW::HookStatus*, GW::Packet::StoC::AgentState* packet)
    {
        if (g_instance && packet) {
            g_instance->OnAgentStateChanged(packet->agent_id, (packet->state & AGENT_STATE_DEAD) != 0);
        }
    }

    void OnAgentAdd(GW::HookStatus*, GW::Packet::StoC::AgentAdd* packet)
    {
        if (g_instance && packet && packet->type == 4 && packet->flags == 0) {
            g_instance->OnItemDropped(packet->agent_type, packet->position);
        }
    }

    void OnItemUpdateOwner(GW::HookStatus*, GW::Packet::StoC::ItemUpdateOwner* packet)
    {
        if (g_instance && packet) {
            g_instance->OnItemOwnerChanged(packet->item_id, packet->owner_agent_id);
        }
    }

    void OnItemReuseId(GW::HookStatus*, GW::Packet::StoC::ItemGeneral_ReuseID* packet)
    {
        if (g_instance && packet) {
            g_instance->OnItemIdReused(packet->item_id);
        }
    }

    void OnGenericModifier(GW::HookStatus*, GW::Packet::StoC::GenericModifier* packet)
    {
        namespace ValueID = GW::Packet::StoC::GenericValueID;
        if (!g_instance || !packet || packet->value >= 0.f) {
            return;
        }
        if (packet->type == ValueID::damage || packet->type == ValueID::critical || packet->type == ValueID::armorignoring) {
            g_instance->OnAgentDamaged(packet->target_id, packet->cause_id);
        }
    }

    void OnMapLoad(GW::HookStatus*, GW::Packet::StoC::MapLoaded*)
    {
        if (g_instance) {
            g_instance->OnMapLoaded();
        }
    }

    void OnChat(GW::HookStatus* status, const GW::UI::UIMessage message_id, void* wparam, void*)
    {
        if (!g_instance || !wparam) {
            return;
        }
        const wchar_t* message = nullptr;
        switch (message_id) {
            case GW::UI::UIMessage::kWriteToChatLog:
                message = static_cast<GW::UI::UIPacket::kWriteToChatLog*>(wparam)->message;
                break;
            case GW::UI::UIMessage::kPrintChatMessage:
                message = static_cast<GW::UI::UIPacket::kPrintChatMessage*>(wparam)->message;
                break;
            case GW::UI::UIMessage::kLogChatMessage:
                message = static_cast<GW::UI::UIPacket::kLogChatMessage*>(wparam)->message;
                break;
            default:
                return;
        }
        // kWriteToChatLog is the first stage each server message goes through; the later two would double count drops.
        if (message_id == GW::UI::UIMessage::kWriteToChatLog) {
            g_instance->OnDropMessage(message);
        }
        if (g_instance->OnChatMessage(message)) {
            status->blocked = true;
        }
    }

    void OnWorldAction(GW::HookStatus*, GW::UI::UIMessage, void* wparam, void*)
    {
        const auto* action = static_cast<GW::UI::UIPacket::kSendWorldAction*>(wparam);
        if (g_instance && action && action->action_id == GW::WorldActionId::InteractGadget) {
            g_instance->OnGadgetInteract(action->agent_id);
        }
    }

    void __cdecl OnDecoded(void* param, const wchar_t* decoded)
    {
        if (g_instance) {
            g_instance->OnStringDecoded(reinterpret_cast<uintptr_t>(param), decoded);
        }
    }

    std::string WideToUtf8(const wchar_t* str)
    {
        if (!str) {
            return "";
        }
        const int len = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
        if (len <= 1) {
            return "";
        }
        std::string out(static_cast<size_t>(len) - 1, '\0');
        WideCharToMultiByte(CP_UTF8, 0, str, -1, out.data(), len, nullptr, nullptr);
        return out;
    }

    const wchar_t* SkipNumericArg(const wchar_t* p)
    {
        while (*p & 0x8000) {
            p++;
        }
        return *p ? p + 1 : p;
    }

    const wchar_t* FindArgEnd(const wchar_t* p)
    {
        while (*p && *p != ARG_END) {
            const auto c = *p++;
            if (c == ARG_LITERAL) {
                while (*p && *p != ARG_END) {
                    p++;
                }
                if (*p) {
                    p++;
                }
            }
            else if (c >= ARG_FIRST && c <= 0x10E) {
                p = FindArgEnd(p);
                if (*p) {
                    p++;
                }
            }
            else if ((c >= 0x101 && c <= 0x106) || c == ARG_PLAYER_NUMBER) {
                p = SkipNumericArg(p);
            }
        }
        return p;
    }

    struct ParsedDropMessage {
        std::wstring dropper;
        std::wstring item;
        uint32_t player_number = 0;
        std::wstring player_name;
    };

    ParsedDropMessage ParseDropMessage(const wchar_t* message)
    {
        ParsedDropMessage parsed;
        const wchar_t* p = message + 1;
        while (*p) {
            const auto c = *p++;
            if (c == ARG_FIRST || c == ARG_SECOND) {
                const auto* end = FindArgEnd(p);
                // The message ends with stray "0x2 0x10B"-like words after the real arguments; keep the first value.
                if (auto& target = c == ARG_FIRST ? parsed.dropper : parsed.item; target.empty()) {
                    target.assign(p, end);
                }
                p = *end ? end + 1 : end;
            }
            else if (c == ARG_PLAYER_NUMBER) {
                parsed.player_number = *p >= 0x100 ? *p - 0x100u : 0;
                p = SkipNumericArg(p);
            }
            else if (c == PLAYER_NAME_TOKEN && *p == ARG_LITERAL) {
                const auto* name_start = ++p;
                while (*p && *p != ARG_END) {
                    p++;
                }
                parsed.player_name.assign(name_start, p);
            }
        }
        return parsed;
    }

    std::string StripMarkupToSingleLine(const std::string& raw)
    {
        std::string out;
        bool in_tag = false;
        for (const char c : raw) {
            if (c == '<') {
                in_tag = true;
            }
            else if (c == '>') {
                in_tag = false;
            }
            else if (!in_tag) {
                if (c == '\n' || c == '\r') {
                    if (!out.empty() && !out.ends_with(" | ")) {
                        out += " | ";
                    }
                }
                else {
                    out += c;
                }
            }
        }
        while (out.ends_with(" | ")) {
            out.erase(out.size() - 3);
        }
        return out;
    }

    uint32_t ExtractEncodedValue(const wchar_t* msg)
    {
        for (size_t i = 0; msg[i]; i++) {
            if (msg[i] == 0x101 && msg[i + 1] >= 0x100) {
                return GW::UI::EncStrToUInt32(&msg[i + 1]);
            }
        }
        return 0;
    }

    const char* EventTypeLabel(const FarmEventType type)
    {
        switch (type) {
            case FarmEventType::Kill: return "kill";
            case FarmEventType::Drop: return "drop";
            case FarmEventType::Gold: return "gold";
        }
        return "?";
    }

    const char* FavorLabel(const FavorState state)
    {
        switch (state) {
            case FavorState::Active: return "yes";
            case FavorState::Inactive: return "no";
            case FavorState::Unknown: return "unknown";
        }
        return "unknown";
    }

    const char* ItemTypeLabel(const uint32_t raw)
    {
        using GW::Constants::ItemType;
        switch (static_cast<ItemType>(raw)) {
            case ItemType::Salvage: return "Salvage";
            case ItemType::Axe: return "Axe";
            case ItemType::Bag: return "Bag";
            case ItemType::Boots: return "Boots";
            case ItemType::Bow: return "Bow";
            case ItemType::Bundle: return "Bundle";
            case ItemType::Chestpiece: return "Chestpiece";
            case ItemType::Rune_Mod: return "Rune/Mod";
            case ItemType::Usable: return "Usable";
            case ItemType::Dye: return "Dye";
            case ItemType::Materials_Zcoins: return "Material";
            case ItemType::Offhand: return "Offhand";
            case ItemType::Gloves: return "Gloves";
            case ItemType::Hammer: return "Hammer";
            case ItemType::Headpiece: return "Headpiece";
            case ItemType::CC_Shards: return "CC Shards";
            case ItemType::Key: return "Key";
            case ItemType::Leggings: return "Leggings";
            case ItemType::Gold_Coin: return "Gold";
            case ItemType::Quest_Item: return "Quest Item";
            case ItemType::Wand: return "Wand";
            case ItemType::Shield: return "Shield";
            case ItemType::Staff: return "Staff";
            case ItemType::Sword: return "Sword";
            case ItemType::Kit: return "Kit";
            case ItemType::Trophy: return "Trophy";
            case ItemType::Scroll: return "Scroll";
            case ItemType::Daggers: return "Daggers";
            case ItemType::Present: return "Present";
            case ItemType::Minipet: return "Minipet";
            case ItemType::Scythe: return "Scythe";
            case ItemType::Spear: return "Spear";
            case ItemType::Storybook: return "Storybook";
            case ItemType::Costume: return "Costume";
            case ItemType::Costume_Headpiece: return "Costume Headpiece";
            default: return "Unknown";
        }
    }

    const char* ProfessionLabel(const uint32_t raw)
    {
        constexpr const char* labels[] = {"", "Warrior", "Ranger", "Monk", "Necromancer", "Mesmer",
            "Elementalist", "Assassin", "Ritualist", "Paragon", "Dervish"};
        return raw < std::size(labels) ? labels[raw] : "?";
    }

    const char* AttributeLabel(const uint32_t raw)
    {
        using GW::Constants::AttributeByte;
        switch (static_cast<AttributeByte>(raw)) {
            case AttributeByte::FastCasting: return "Fast Casting";
            case AttributeByte::IllusionMagic: return "Illusion Magic";
            case AttributeByte::DominationMagic: return "Domination Magic";
            case AttributeByte::InspirationMagic: return "Inspiration Magic";
            case AttributeByte::BloodMagic: return "Blood Magic";
            case AttributeByte::DeathMagic: return "Death Magic";
            case AttributeByte::SoulReaping: return "Soul Reaping";
            case AttributeByte::Curses: return "Curses";
            case AttributeByte::AirMagic: return "Air Magic";
            case AttributeByte::EarthMagic: return "Earth Magic";
            case AttributeByte::FireMagic: return "Fire Magic";
            case AttributeByte::WaterMagic: return "Water Magic";
            case AttributeByte::EnergyStorage: return "Energy Storage";
            case AttributeByte::HealingPrayers: return "Healing Prayers";
            case AttributeByte::SmitingPrayers: return "Smiting Prayers";
            case AttributeByte::ProtectionPrayers: return "Protection Prayers";
            case AttributeByte::DivineFavor: return "Divine Favor";
            case AttributeByte::Strength: return "Strength";
            case AttributeByte::AxeMastery: return "Axe Mastery";
            case AttributeByte::HammerMastery: return "Hammer Mastery";
            case AttributeByte::Swordsmanship: return "Swordsmanship";
            case AttributeByte::Tactics: return "Tactics";
            case AttributeByte::BeastMastery: return "Beast Mastery";
            case AttributeByte::Expertise: return "Expertise";
            case AttributeByte::WildernessSurvival: return "Wilderness Survival";
            case AttributeByte::Marksmanship: return "Marksmanship";
            case AttributeByte::DaggerMastery: return "Dagger Mastery";
            case AttributeByte::DeadlyArts: return "Deadly Arts";
            case AttributeByte::ShadowArts: return "Shadow Arts";
            case AttributeByte::Communing: return "Communing";
            case AttributeByte::RestorationMagic: return "Restoration Magic";
            case AttributeByte::ChannelingMagic: return "Channeling Magic";
            case AttributeByte::CriticalStrikes: return "Critical Strikes";
            case AttributeByte::SpawningPower: return "Spawning Power";
            case AttributeByte::SpearMastery: return "Spear Mastery";
            case AttributeByte::Command: return "Command";
            case AttributeByte::Motivation: return "Motivation";
            case AttributeByte::Leadership: return "Leadership";
            case AttributeByte::ScytheMastery: return "Scythe Mastery";
            case AttributeByte::WindPrayers: return "Wind Prayers";
            case AttributeByte::EarthPrayers: return "Earth Prayers";
            case AttributeByte::Mysticism: return "Mysticism";
            case AttributeByte::None: return "None";
            default: return "Unknown";
        }
    }

    const char* DamageTypeLabel(const uint32_t raw)
    {
        constexpr const char* labels[] = {"Blunt", "Piercing", "Slashing", "Cold", "Lightning", "Fire", "Chaos",
            "Dark", "Holy", "Nature", "Sacrifice", "Earth", "Generic", "Dark"};
        return raw < std::size(labels) ? labels[raw] : "";
    }

    const GW::ItemModifier* FindModifier(const std::vector<GW::ItemModifier>& mods, const uint32_t identifier)
    {
        const auto it = std::ranges::find_if(mods, [identifier](const GW::ItemModifier& m) { return m.identifier() == identifier; });
        return it == mods.end() ? nullptr : &*it;
    }

    std::string FormatRawMods(const std::vector<GW::ItemModifier>& mods)
    {
        std::string out;
        for (const auto& mod : mods) {
            if (!out.empty()) {
                out += "; ";
            }
            char buf[32];
            std::snprintf(buf, sizeof(buf), "0x%x:%u,%u", mod.identifier(), mod.arg1(), mod.arg2());
            out += buf;
        }
        return out;
    }

    ImU32 ArgbToImU32(const uint32_t argb)
    {
        return IM_COL32((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, (argb >> 24) & 0xFF);
    }

    ImU32 RarityColor(const std::string& rarity)
    {
        using namespace GW::Chat::TextColor;
        if (rarity == "Enhance") return ArgbToImU32(ColorItemEnhance);
        if (rarity == "Uncommon") return ArgbToImU32(ColorItemUncommon);
        if (rarity == "Rare") return ArgbToImU32(ColorItemRare);
        if (rarity == "Unique") return ArgbToImU32(ColorItemUnique);
        if (rarity == "UniquePvp") return ArgbToImU32(ColorItemUniquePvp);
        return ArgbToImU32(ColorItemCommon);
    }

    std::string CsvField(const std::string& raw, const char sep)
    {
        if (raw.find_first_of(std::string{sep, '"', '\n'}) == std::string::npos) {
            return raw;
        }
        std::string out = "\"";
        for (const char c : raw) {
            if (c == '"') {
                out += '"';
            }
            out += c;
        }
        out += '"';
        return out;
    }

    std::vector<std::string> SplitCsvLine(const std::string& line, const char sep)
    {
        std::vector<std::string> fields(1);
        bool quoted = false;
        for (size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (quoted) {
                if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                    fields.back() += '"';
                    ++i;
                }
                else if (c == '"') {
                    quoted = false;
                }
                else {
                    fields.back() += c;
                }
            }
            else if (c == '"') {
                quoted = true;
            }
            else if (c == sep) {
                fields.emplace_back();
            }
            else if (c != '\r') {
                fields.back() += c;
            }
        }
        return fields;
    }

    std::string JsonString(const std::string& raw)
    {
        std::string out = "\"";
        for (const char c : raw) {
            if (c == '"' || c == '\\') {
                out += '\\';
                out += c;
            }
            else if (static_cast<unsigned char>(c) < 0x20) {
                out += ' ';
            }
            else if (c == '<') {
                out += "\\u003c";
            }
            else {
                out += c;
            }
        }
        return out + "\"";
    }

    std::string ReadWholeFile(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    uint32_t ShapeMapId(const std::filesystem::path& path)
    {
        constexpr std::string_view key = "{\"map_id\":";
        std::string head(64, '\0');
        std::ifstream in(path, std::ios::binary);
        in.read(head.data(), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<size_t>(in.gcount()));
        return head.starts_with(key) ? std::strtoul(head.c_str() + key.size(), nullptr, 10) : 0;
    }

    // Opened with no sharing so several game clients never write the same file at once; false = busy, retry later.
    bool EditFileLocked(const std::filesystem::path& path, const std::function<bool(std::string&)>& edit)
    {
        const auto handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return false;
        }
        LARGE_INTEGER size{};
        bool ok = GetFileSizeEx(handle, &size) != 0;
        std::string content(ok ? static_cast<size_t>(size.QuadPart) : 0, '\0');
        DWORD read = 0;
        ok = ok && (content.empty() || (ReadFile(handle, content.data(), static_cast<DWORD>(content.size()), &read, nullptr) && read == content.size()));
        if (ok) {
            const auto before = content;
            if (edit(content) && content != before) {
                const size_t keep = content.starts_with(before) ? before.size() : 0;
                LARGE_INTEGER at{};
                at.QuadPart = static_cast<LONGLONG>(keep);
                const auto to_write = static_cast<DWORD>(content.size() - keep);
                DWORD written = 0;
                ok = SetFilePointerEx(handle, at, nullptr, FILE_BEGIN) && WriteFile(handle, content.data() + keep, to_write, &written, nullptr)
                     && written == to_write && SetEndOfFile(handle);
            }
        }
        CloseHandle(handle);
        return ok;
    }

    std::vector<std::string> SplitLines(const std::string& content)
    {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start < content.size()) {
            auto end = content.find('\n', start);
            if (end == std::string::npos) {
                end = content.size();
            }
            auto line = content.substr(start, end - start);
            if (line.ends_with('\r')) {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            start = end + 1;
        }
        return lines;
    }
}

DLLAPI ToolboxPlugin* ToolboxPluginInstance()
{
    static FarmLogger instance;
    return &instance;
}

void FarmLogger::Initialize(ImGuiContext* ctx, const ImGuiAllocFns allocator_fns, const HMODULE toolbox_dll)
{
    ToolboxUIPlugin::Initialize(ctx, allocator_fns, toolbox_dll);
    can_show_in_main_window = true;
    g_instance = this;
    ResetSession();

    wchar_t list_sep[4] = {};
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SLIST, list_sep, static_cast<int>(std::size(list_sep))) == 2
        && list_sep[0] > L' ' && list_sep[0] < 0x7F && list_sep[0] != L'"') {
        csv_sep = static_cast<char>(list_sep[0]);
    }
    csv_header = CSV_HEADER;
    std::ranges::replace(csv_header, ';', csv_sep);
    csv_header = "sep=" + std::string(1, csv_sep) + "\n" + csv_header;
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::AgentState>(&OnAgentState_Entry, OnAgentState);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::AgentAdd>(&OnAgentAdd_Entry, OnAgentAdd);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::ItemUpdateOwner>(&OnItemUpdateOwner_Entry, OnItemUpdateOwner);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::ItemGeneral_ReuseID>(&OnItemReuseId_Entry, OnItemReuseId);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::MapLoaded>(&OnMapLoad_Entry, OnMapLoad);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::GenericModifier>(&OnGenericModifier_Entry, OnGenericModifier);
    for (const auto message_id : {GW::UI::UIMessage::kPrintChatMessage, GW::UI::UIMessage::kLogChatMessage, GW::UI::UIMessage::kWriteToChatLog}) {
        GW::UI::RegisterUIMessageCallback(&OnChat_Entry, message_id, OnChat, -0x4600);
    }
    GW::UI::RegisterUIMessageCallback(&OnWorldAction_Entry, GW::UI::UIMessage::kSendWorldAction, OnWorldAction);
}

void FarmLogger::SignalTerminate()
{
    ToolboxUIPlugin::SignalTerminate();
    GW::StoC::RemoveCallback<GW::Packet::StoC::AgentState>(&OnAgentState_Entry);
    GW::StoC::RemoveCallback<GW::Packet::StoC::AgentAdd>(&OnAgentAdd_Entry);
    GW::StoC::RemoveCallback<GW::Packet::StoC::ItemUpdateOwner>(&OnItemUpdateOwner_Entry);
    GW::StoC::RemoveCallback<GW::Packet::StoC::ItemGeneral_ReuseID>(&OnItemReuseId_Entry);
    GW::StoC::RemoveCallback<GW::Packet::StoC::MapLoaded>(&OnMapLoad_Entry);
    GW::StoC::RemoveCallback<GW::Packet::StoC::GenericModifier>(&OnGenericModifier_Entry);
    GW::UI::RemoveUIMessageCallback(&OnChat_Entry);
    GW::UI::RemoveUIMessageCallback(&OnWorldAction_Entry);
    terminating = true;
    terminate_requested_at = TIMER_INIT();
    while (!pending.empty()) {
        Commit(std::move(pending.front()));
        pending.pop_front();
    }
    // Still locked at unload: save to a side file rather than dropping the lines.
    if (!unwritten_lines.empty()) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t suffix[48];
        std::swprintf(suffix, std::size(suffix), L"_unsaved_%04d-%02d-%02d_%02d%02d%02d.csv", st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond);
        for (auto& [path, line] : unwritten_lines) {
            path = path.parent_path() / (path.stem().wstring() + suffix);
        }
        FlushCsvLines();
    }
}

bool FarmLogger::CanTerminate()
{
    // GW still holds a pointer to OnDecoded for each in-flight decode; unloading before they land would crash.
    if (outstanding_decodes == 0 || TIMER_DIFF(terminate_requested_at) >= TERMINATE_DECODE_TIMEOUT_MS) {
        g_instance = nullptr;
        return true;
    }
    return false;
}

void FarmLogger::LoadSettings(const wchar_t* folder)
{
    ToolboxUIPlugin::LoadSettings(folder);
    csv_folder = std::filesystem::path(folder) / L"FarmLogger";
    LoadSetting("log_others_drops", log_others_drops);
    RefreshFarmFiles();
    LoadExits();
}

void FarmLogger::SaveSettings(const wchar_t* folder)
{
    SaveSetting("log_others_drops", log_others_drops);
    ToolboxUIPlugin::SaveSettings(folder);
}

void FarmLogger::ResetSession()
{
    session = SessionStats{};
    session.start = TIMER_INIT();
    recent.clear();
}

// A reconnect to the same instance loads the map again, but its clock runs on, so it stays the same run.
void FarmLogger::UpdateRunId()
{
    if (!run_id_stale) {
        return;
    }
    run_id_stale = false;
    const auto entered = std::time(nullptr) - static_cast<std::time_t>(GW::Map::GetInstanceTime() / 1000);
    if (run_map_id == current_map_id && std::abs(static_cast<long long>(entered - run_entered)) <= SAME_RUN_SECONDS) {
        return;
    }
    run_map_id = current_map_id;
    run_entered = entered;
    std::tm local{};
    localtime_s(&local, &entered);
    char id[32];
    std::strftime(id, sizeof(id), "%Y%m%d-%H%M%S", &local);
    run_id = id;
}

FarmEvent FarmLogger::MakeEvent(const FarmEventType type)
{
    UpdateRunId();
    FarmEvent event;
    event.type = type;
    event.created = TIMER_INIT();
    event.map_id = current_map_id;
    event.map_name = map_name;
    event.run_id = run_id;
    event.hard_mode = hard_mode;
    event.party_players = party_players;
    event.party_heroes = party_heroes;
    event.party_henchmen = party_henchmen;
    event.favor = favor;
    event.favor_minutes = favor_minutes;
    GetLocalTime(&event.when);
    return event;
}

void FarmLogger::QueueForDecode(FarmEvent&& event)
{
    event.id = next_event_id++;
    const auto id = event.id;
    const std::pair<DecodeSlot, std::wstring> to_decode[] = {
        {DecodeName, event.enc_name},
        {DecodeInfo, event.enc_info},
        {DecodeKiller, event.enc_killer},
        {DecodeDropper, event.enc_dropper},
    };
    for (const auto& [slot, enc] : to_decode) {
        event.decodes_left += enc.empty() ? 0 : 1;
    }
    pending.push_back(std::move(event));

    for (const auto& [slot, enc] : to_decode) {
        if (!enc.empty()) {
            ++outstanding_decodes;
            GW::UI::AsyncDecodeStr(enc.c_str(), OnDecoded, reinterpret_cast<void*>(id << DECODE_SLOT_BITS | slot));
        }
    }
}

FarmEvent* FarmLogger::FindEvent(const uintptr_t event_id)
{
    const auto matches = [event_id](const FarmEvent& e) { return e.id == event_id; };
    if (const auto it = std::ranges::find_if(pending, matches); it != pending.end()) {
        return &*it;
    }
    if (const auto it = std::ranges::find_if(recent, matches); it != recent.end()) {
        return &*it;
    }
    if (const auto it = std::ranges::find_if(recent_kills, matches); it != recent_kills.end()) {
        return &*it;
    }
    return nullptr;
}

void FarmLogger::OnStringDecoded(const uintptr_t param, const wchar_t* decoded)
{
    if (outstanding_decodes > 0) {
        --outstanding_decodes;
    }
    const auto slot = static_cast<DecodeSlot>(param & ((1u << DECODE_SLOT_BITS) - 1));
    if (slot == DecodeMapName) {
        if ((param >> DECODE_SLOT_BITS) == map_name_for && decoded) {
            map_name = decoded;
        }
        return;
    }
    if (slot == DecodeChatItem || slot == DecodeChatDropper) {
        const auto msg = std::ranges::find_if(drop_messages, [id = param >> DECODE_SLOT_BITS](const DropMessage& m) { return m.id == id; });
        if (msg != drop_messages.end()) {
            (slot == DecodeChatItem ? msg->item_name : msg->dropper_name) = StripMarkupToSingleLine(WideToUtf8(decoded));
        }
        return;
    }
    if (slot == DecodeGuessName) {
        const auto id = static_cast<uint32_t>(param >> DECODE_SLOT_BITS);
        const auto name = StripMarkupToSingleLine(WideToUtf8(decoded));
        guess_names[id] = name;
        for (const auto& guess : pending_guesses) {
            if (guess.destination_id == id) {
                ApplyGuess(guess.map_id, guess.x, guess.y, name);
            }
        }
        std::erase_if(pending_guesses, [id](const PendingGuess& g) { return g.destination_id == id; });
        return;
    }
    if (slot == DecodeChatChest) {
        const auto chest = std::ranges::find_if(chest_messages, [id = param >> DECODE_SLOT_BITS](const ChestMessage& m) { return m.id == id; });
        if (chest != chest_messages.end()) {
            chest->decoded = StripMarkupToSingleLine(WideToUtf8(decoded));
        }
        return;
    }
    auto* event = FindEvent(param >> DECODE_SLOT_BITS);
    if (!event) {
        return;
    }
    if (event->decodes_left > 0) {
        --event->decodes_left;
    }

    const auto text = WideToUtf8(decoded);
    switch (slot) {
        case DecodeInfo:
            event->info = StripMarkupToSingleLine(text);
            return;
        case DecodeKiller:
            event->foe.killer = StripMarkupToSingleLine(text);
            return;
        case DecodeDropper:
            event->dropper = StripMarkupToSingleLine(text);
            return;
        case DecodeName:
        case DecodeMapName:
        case DecodeChatItem:
        case DecodeChatDropper:
        case DecodeChatChest:
        case DecodeGuessName:
            break;
    }

    event->name = StripMarkupToSingleLine(text);
    constexpr std::string_view prefix = "<c=@";
    if (!text.starts_with(prefix)) {
        return;
    }
    const auto tag_end = text.find('>', prefix.size());
    if (tag_end == std::string::npos) {
        return;
    }
    auto tag = text.substr(prefix.size(), tag_end - prefix.size());
    if (tag.starts_with("Item")) {
        tag.erase(0, 4);
    }
    event->rarity = std::move(tag);
}

bool FarmLogger::OnChatMessage(const wchar_t* message)
{
    if (!message || !message[0] || !message[1]) {
        return false;
    }
    const auto set_favor = [this](const FavorState state, const uint32_t minutes) {
        favor = state;
        favor_minutes = minutes;
        favor_updated_at = TIMER_INIT();
    };
    const bool requested_by_us = favor_requested_at && TIMER_DIFF(favor_requested_at) < FAVOR_REPLY_WINDOW_MS;

    if (message[0] == 0x8102) {
        switch (message[1]) {
            case 0x223F:
                set_favor(FavorState::Active, ExtractEncodedValue(message));
                return requested_by_us;
            case 0x2240:
                set_favor(FavorState::Inactive, 0);
                return requested_by_us;
            case 0x23E2:
            case 0x23E3:
            case 0x23E5:
                set_favor(FavorState::Active, 0);
                return false;
            case 0x23E4:
            case 0x23E6:
                set_favor(FavorState::Inactive, 0);
                return false;
            default:
                return false;
        }
    }
    if (message[0] == 0x8101 && message[1] == 0x7B91) {
        set_favor(FavorState::Active, ExtractEncodedValue(message));
    }
    else if (message[0] == 0x8101 && message[1] == 0x7B92) {
        set_favor(FavorState::Inactive, 0);
    }
    return false;
}

void FarmLogger::OnAgentStateChanged(const uint32_t agent_id, const bool dead)
{
    if (agent_id == GW::Agents::GetControlledCharacterId()) {
        player_dead = dead;
    }
    if (!dead) {
        dead_agents.erase(agent_id);
        return;
    }
    if (!ShouldLog() || dead_agents.contains(agent_id)) {
        return;
    }
    const auto* agent = GW::Agents::GetAgentByID(agent_id);
    const auto* living = agent ? agent->GetAsAgentLiving() : nullptr;
    if (!living || living->allegiance != GW::Constants::Allegiance::Enemy) {
        return;
    }
    if (auto* npc = GW::Agents::GetNPCByID(living->player_number); npc && (npc->IsSpirit() || npc->IsMinion())) {
        return;
    }
    dead_agents.insert(agent_id);

    auto event = MakeEvent(FarmEventType::Kill);
    auto& foe = event.foe;
    foe.agent_id = agent_id;
    foe.level = living->level;
    foe.model = living->player_number;
    foe.primary = static_cast<uint32_t>(living->primary);
    foe.secondary = static_cast<uint32_t>(living->secondary);
    foe.boss = living->GetHasBossGlow();
    foe.x = living->pos.x;
    foe.y = living->pos.y;
    if (const wchar_t* enc = GW::Agents::GetAgentEncName(living)) {
        event.enc_name = enc;
    }

    if (const auto hitter = last_hitter.find(agent_id); hitter != last_hitter.end()) {
        foe.killer_agent_id = hitter->second;
        if (hitter->second == GW::Agents::GetControlledCharacterId()) {
            foe.killer = "me";
        }
        else if (const wchar_t* enc = GW::Agents::GetAgentEncName(hitter->second)) {
            event.enc_killer = enc;
        }
    }

    QueueForDecode(std::move(event));
}

void FarmLogger::OnAgentDamaged(const uint32_t target_id, const uint32_t cause_id)
{
    if (cause_id) {
        last_hitter[target_id] = cause_id;
    }
}

void FarmLogger::OnGadgetInteract(const uint32_t agent_id)
{
    last_gadget_interact = agent_id;
    last_gadget_interact_at = TIMER_INIT();
}

// Locked chests are recognised by their gadget type. Other chests (e.g. Undercity) only once we opened them and loot
// spawned next to them; the gadget is then remembered for the map, since party members open it seconds apart.
bool FarmLogger::IsNearChest(const GW::Vec2f& pos)
{
    const auto* agents = GW::Agents::GetAgentArray();
    if (!agents) {
        return false;
    }
    const bool recent_interact = last_gadget_interact && TIMER_DIFF(last_gadget_interact_at) < CHEST_INTERACT_WINDOW_MS;
    for (const auto* agent : *agents) {
        const auto* gadget = agent ? agent->GetAsAgentGadget() : nullptr;
        if (!gadget) {
            continue;
        }
        const bool opened_by_us = recent_interact && gadget->agent_id == last_gadget_interact;
        if (gadget->extra_type != static_cast<uint32_t>(GW::Constants::ModelID::LockedChest) && !opened_by_us
            && !chest_gadgets.contains(gadget->agent_id)) {
            continue;
        }
        const auto dx = gadget->pos.x - pos.x;
        const auto dy = gadget->pos.y - pos.y;
        if (dx * dx + dy * dy <= CHEST_DROP_RADIUS * CHEST_DROP_RADIUS) {
            chest_gadgets.insert(gadget->agent_id);
            return true;
        }
    }
    return false;
}

void FarmLogger::OnItemDropped(const uint32_t item_id, const GW::Vec2f& pos)
{
    if (!ShouldLog() || seen_items.contains(item_id)) {
        return;
    }
    const auto* item = GW::Items::GetItemById(item_id);
    if (!item || item->type == GW::Constants::ItemType::Bundle) {
        return;
    }
    seen_items.insert(item_id);
    const bool near_chest = IsNearChest(pos);

    if (item->type == GW::Constants::ItemType::Gold_Coin) {
        auto event = MakeEvent(FarmEventType::Gold);
        event.near_chest = near_chest;
        event.item_id = item_id;
        event.name = "Gold";
        event.quantity = item->value;
        event.value = item->value;
        QueueForDecode(std::move(event));
        return;
    }

    auto event = MakeEvent(FarmEventType::Drop);
    event.near_chest = near_chest;
    event.item_id = item_id;
    if (item->name_enc) {
        event.enc_item_name = item->name_enc;
    }
    event.quantity = item->quantity > 0 ? item->quantity : 1;
    event.value = item->value;
    event.model_id = item->model_id;
    event.model_file_id = item->model_file_id;
    event.item_type = static_cast<uint32_t>(item->type);
    event.profession = item->profession;
    event.interaction = item->interaction;
    event.item_formula = item->item_formula;
    event.dye = item->dye;
    event.customized = item->customized && *item->customized;
    if (item->mod_struct && item->mod_struct_size) {
        event.raw_mods.assign(item->mod_struct, item->mod_struct + item->mod_struct_size);
    }
    if (const auto* req = FindModifier(event.raw_mods, MOD_REQUIREMENT)) {
        event.req_value = req->arg2() & 0xf;
        event.req_attribute = AttributeLabel(req->arg1());
    }
    if (const auto* dmg = FindModifier(event.raw_mods, MOD_DAMAGE)) {
        event.damage_min = dmg->arg2() & 0xff;
        event.damage_max = dmg->arg1() & 0xff;
        if (const auto* dmg_type = FindModifier(event.raw_mods, MOD_DAMAGE_TYPE)) {
            event.damage_type = DamageTypeLabel(dmg_type->arg1());
        }
    }
    const wchar_t* enc = item->complete_name_enc && *item->complete_name_enc ? item->complete_name_enc : item->name_enc;
    if (enc) {
        event.enc_name = enc;
    }
    if (item->info_string && *item->info_string) {
        event.enc_info = item->info_string;
    }
    QueueForDecode(std::move(event));
}

void FarmLogger::OnItemOwnerChanged(const uint32_t item_id, const uint32_t owner_agent_id)
{
    item_owners[item_id] = owner_agent_id;
}

// GW recycles the id of a picked up item for the next one created; without this the next gold pile on that id was skipped.
void FarmLogger::OnItemIdReused(const uint32_t item_id)
{
    seen_items.erase(item_id);
    item_owners.erase(item_id);
}

void FarmLogger::OnMapLoaded()
{
    map_changed = true;
    run_id_stale = true;
    dead_agents.clear();
    seen_items.clear();
    item_owners.clear();
    last_hitter.clear();
    drop_messages.clear();
    chest_messages.clear();
    chest_gadgets.clear();
    last_gadget_interact = 0;
}

void FarmLogger::OnDropMessage(const wchar_t* message)
{
    if (!ShouldLog() || !message || message[0] < 0x7E0 || message[0] > 0x7FF) {
        return;
    }
    const auto reserved_name = [](const ParsedDropMessage& p) -> std::string {
        if (!p.player_name.empty()) {
            return WideToUtf8(p.player_name.c_str());
        }
        if (p.player_number) {
            const wchar_t* name = GW::PlayerMgr::GetPlayerName(p.player_number);
            return name && *name ? WideToUtf8(name) : "player #" + std::to_string(p.player_number);
        }
        return "";
    };
    if (message[0] == MSG_CHEST_REVEALS) {
        chest_messages.push_back({next_event_id++, TIMER_INIT(), message, "", reserved_name(ParseDropMessage(message))});
        const auto& stored = chest_messages.back();
        ++outstanding_decodes;
        GW::UI::AsyncDecodeStr(stored.message.c_str(), OnDecoded, reinterpret_cast<void*>(stored.id << DECODE_SLOT_BITS | DecodeChatChest));
        return;
    }
    if (message[0] != MSG_FOE_DROPS && message[0] != MSG_FOE_DROPS_RESERVED) {
        return;
    }
    auto parsed = ParseDropMessage(message);
    if (parsed.dropper.empty() || parsed.item.empty() || parsed.dropper.starts_with(PLAYER_NAME_TOKEN)) {
        return;
    }
    ++drop_messages_seen;

    DropMessage drop;
    drop.id = next_event_id++;
    drop.time = TIMER_INIT();
    drop.enc_dropper = std::move(parsed.dropper);
    drop.enc_item = std::move(parsed.item);
    if (message[0] == MSG_FOE_DROPS) {
        drop.reserved_for = "free";
    }
    else {
        drop.reserved_for = reserved_name(parsed);
    }
    drop_messages.push_back(std::move(drop));
    const auto& stored = drop_messages.back();
    outstanding_decodes += 2;
    GW::UI::AsyncDecodeStr(stored.enc_item.c_str(), OnDecoded, reinterpret_cast<void*>(stored.id << DECODE_SLOT_BITS | DecodeChatItem));
    GW::UI::AsyncDecodeStr(stored.enc_dropper.c_str(), OnDecoded, reinterpret_cast<void*>(stored.id << DECODE_SLOT_BITS | DecodeChatDropper));
}

const FarmEvent* FarmLogger::FindLatestKill(const std::wstring& enc_name, const std::string& name, const clock_t not_after) const
{
    const FarmEvent* best = nullptr;
    const auto consider = [&](const FarmEvent& e) {
        if (e.type != FarmEventType::Kill || e.created > not_after || not_after - e.created > KILL_LOOKBACK_MS) {
            return;
        }
        if (e.enc_name != enc_name && (name.empty() || e.name != name)) {
            return;
        }
        if (!best || e.created > best->created) {
            best = &e;
        }
    };
    std::ranges::for_each(pending, consider);
    std::ranges::for_each(recent_kills, consider);
    return best;
}

void FarmLogger::MatchDropMessages()
{
    for (auto chest = chest_messages.begin(); chest != chest_messages.end();) {
        // The item argument in the chest message is usually not encoded like the item's own name, so the decoded text is
        // compared too. Players open a chest a few seconds apart and often get the same item name: take the closest in time.
        auto event = pending.end();
        long best_gap = DROP_MESSAGE_MATCH_WINDOW_MS + 1;
        for (auto it = pending.begin(); it != pending.end(); ++it) {
            const auto gap = std::abs(static_cast<long>(it->created - chest->time));
            if (it->type != FarmEventType::Drop || it->linked_to_chat || gap >= best_gap) {
                continue;
            }
            if ((!it->enc_item_name.empty() && chest->message.find(it->enc_item_name) != std::wstring::npos)
                || (!it->name.empty() && chest->decoded.find(it->name) != std::string::npos)) {
                event = it;
                best_gap = gap;
            }
        }
        if (event != pending.end()) {
            event->linked_to_chat = true;
            event->source = "chest";
            event->dropper = "Chest";
            event->reserved_for = chest->reserved_for;
            chest = chest_messages.erase(chest);
        }
        else if (TIMER_DIFF(chest->time) > DROP_MESSAGE_TTL_MS) {
            chest = chest_messages.erase(chest);
        }
        else {
            ++chest;
        }
    }

    for (auto msg = drop_messages.begin(); msg != drop_messages.end();) {
        const auto matches = [&msg](const FarmEvent& e) {
            if (e.type != FarmEventType::Drop || e.linked_to_chat
                || std::abs(static_cast<long>(e.created - msg->time)) > DROP_MESSAGE_MATCH_WINDOW_MS) {
                return false;
            }
            if (!e.enc_item_name.empty() && msg->enc_item.find(e.enc_item_name) != std::wstring::npos) {
                return true;
            }
            // The chat item argument is not always encoded like the item's own name; the decoded text is.
            return !msg->item_name.empty() && !e.name.empty()
                   && (msg->item_name.find(e.name) != std::string::npos || e.name.find(msg->item_name) != std::string::npos);
        };
        const auto event = std::ranges::find_if(pending, matches);
        if (event == pending.end()) {
            if (TIMER_DIFF(msg->time) > DROP_MESSAGE_TTL_MS) {
                ++drop_messages_unmatched;
                msg = drop_messages.erase(msg);
            }
            else {
                ++msg;
            }
            continue;
        }

        event->linked_to_chat = true;
        event->source = "foe";
        event->reserved_for = msg->reserved_for;
        const auto* kill = FindLatestKill(msg->enc_dropper, msg->dropper_name, msg->time + 1000);
        if (kill) {
            event->foe = kill->foe;
            event->foe.name = kill->name;
        }
        event->enc_dropper = msg->enc_dropper;
        if (!msg->dropper_name.empty()) {
            event->dropper = msg->dropper_name;
        }
        else {
            ++event->decodes_left;
            ++outstanding_decodes;
            GW::UI::AsyncDecodeStr(msg->enc_dropper.c_str(), OnDecoded, reinterpret_cast<void*>(event->id << DECODE_SLOT_BITS | DecodeDropper));
        }
        msg = drop_messages.erase(msg);
    }
}

void FarmLogger::Commit(FarmEvent&& event)
{
    if (event.type == FarmEventType::Kill) {
        // Kills are not logged; they are only kept to describe the foe a drop came from.
        event.foe.name = event.name;
        ++session.kills;
        session.bosses += event.foe.boss ? 1 : 0;
        recent_kills.push_back(std::move(event));
        if (recent_kills.size() > MAX_RECENT_KILLS) {
            recent_kills.pop_front();
        }
        return;
    }
    if (event.source.empty() && event.near_chest) {
        event.source = "chest";
        event.dropper = "Chest";
    }
    if (event.type == FarmEventType::Gold) {
        session.gold += event.value;
    }
    else {
        if (event.foe.name.empty()) {
            event.foe.name = event.dropper;
        }
        const auto owner_it = item_owners.find(event.item_id);
        const auto owner = owner_it == item_owners.end() ? 0u : owner_it->second;
        const bool for_me = owner != 0 && owner == GW::Agents::GetControlledCharacterId();
        if (owner == 0) {
            event.assigned_to = "free";
        }
        else if (event.linked_to_chat && !event.reserved_for.empty() && event.reserved_for != "free") {
            event.assigned_to = event.reserved_for;
        }
        else if (const auto* players = GW::PlayerMgr::GetPlayerArray()) {
            for (const auto& player : *players) {
                if (player.agent_id == owner && player.name && *player.name) {
                    event.assigned_to = WideToUtf8(player.name);
                    break;
                }
            }
        }
        if (event.assigned_to.empty()) {
            event.assigned_to = "agent #" + std::to_string(owner);
        }
        if (owner != 0 && !for_me && !log_others_drops) {
            return;
        }
        if (event.rarity.empty()) {
            event.rarity = "Common";
        }
        ++session.drops;
        session.drops_for_me += for_me ? 1 : 0;
        session.drops_from_foes += event.source == "foe" ? 1 : 0;
        session.drops_from_chests += event.source == "chest" ? 1 : 0;
        ++session.drops_by_rarity[event.rarity];
    }
    if (event.name.empty()) {
        event.name = "?";
    }

    WriteCsvLine(event);

    recent.push_back(std::move(event));
    if (recent.size() > MAX_RECENT_EVENTS) {
        recent.pop_front();
    }
}

bool FarmLogger::AppendCsvLines(const std::filesystem::path& csv_path, const std::vector<std::string>& lines)
{
    std::error_code ec;
    // A file started by an older build has different columns; move it aside rather than mixing layouts.
    if (!csv_headers_checked.contains(csv_path.wstring())) {
        std::string existing_sep_line;
        std::string existing_header;
        if (std::ifstream existing(csv_path); existing.is_open()) {
            std::getline(existing, existing_sep_line);
            std::getline(existing, existing_header);
        }
        existing_header = existing_sep_line + "\n" + existing_header;
        std::erase(existing_header, '\r');
        if (existing_header + csv_sep + "run_id" == csv_header) {
            const auto add_run_id = [this](std::string& content) {
                std::string upgraded;
                size_t row = 0;
                for (const auto& line : SplitLines(content)) {
                    upgraded += line + (row == 0 ? "" : row == 1 ? csv_sep + std::string("run_id") : std::string(1, csv_sep)) + "\r\n";
                    ++row;
                }
                content = std::move(upgraded);
                return true;
            };
            if (!EditFileLocked(csv_path, add_run_id)) {
                return false;
            }
        }
        else if (!existing_sep_line.empty() && existing_header != csv_header) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            wchar_t suffix[48];
            std::swprintf(suffix, std::size(suffix), L"_old_%04d-%02d-%02d_%02d%02d%02d.csv", st.wYear, st.wMonth, st.wDay,
                st.wHour, st.wMinute, st.wSecond);
            std::filesystem::rename(csv_path, csv_path.parent_path() / (csv_path.stem().wstring() + suffix), ec);
            if (ec) {
                return false;
            }
        }
        csv_headers_checked.insert(csv_path.wstring());
    }

    const bool file_exists = std::filesystem::exists(csv_path, ec);
    std::ofstream file(csv_path, std::ios::out | std::ios::app | std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    if (!file_exists) {
        auto header = csv_header;
        header.insert(header.find('\n'), "\r");
        file << header << "\r\n";
    }
    for (const auto& line : lines) {
        file << line << "\r\n";
    }
    return true;
}

void FarmLogger::FlushCsvLines()
{
    last_flush_attempt = TIMER_INIT();
    std::error_code ec;
    std::filesystem::create_directories(csv_folder, ec);
    std::vector<std::pair<std::filesystem::path, std::string>> still_unwritten;
    while (!unwritten_lines.empty()) {
        const auto csv_path = unwritten_lines.front().first;
        std::vector<std::string> lines;
        for (auto it = unwritten_lines.begin(); it != unwritten_lines.end();) {
            if (it->first == csv_path) {
                lines.push_back(std::move(it->second));
                it = unwritten_lines.erase(it);
            }
            else {
                ++it;
            }
        }
        if (!AppendCsvLines(csv_path, lines)) {
            for (auto& line : lines) {
                still_unwritten.emplace_back(csv_path, std::move(line));
            }
        }
    }
    unwritten_lines = std::move(still_unwritten);
}

std::filesystem::path FarmLogger::CsvPathFor(const uint32_t map_id, const std::wstring& name) const
{
    std::wstring file_stem;
    if (name.empty()) {
        file_stem += L"map_" + std::to_wstring(map_id);
    }
    else {
        for (const wchar_t c : name) {
            file_stem += wcschr(L"<>:\"/\\|?*", c) || c < L' ' ? L'_' : c;
        }
    }
    return csv_folder / (file_stem + L".csv");
}

void FarmLogger::RefreshFarmFiles()
{
    const auto picked = farm_file_pick < farm_files.size() ? farm_files[farm_file_pick] : std::filesystem::path{};
    farm_files.clear();
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(csv_folder, ec)) {
        const auto stem = entry.path().stem().wstring();
        if (entry.is_regular_file() && entry.path().extension() == L".csv" && !stem.contains(L"_old_") && !stem.contains(L"_unsaved_")) {
            farm_files.push_back(entry.path());
        }
    }
    std::ranges::sort(farm_files);
    farm_file_maps.clear();
    for (const auto& path : farm_files) {
        std::ifstream csv(path, std::ios::binary);
        std::string line;
        auto sep = csv_sep;
        size_t col_map_id = SIZE_MAX;
        uint32_t map_id = 0;
        while (!map_id && std::getline(csv, line)) {
            if (line.starts_with("sep=") && line.size() > 4) {
                sep = line[4];
                continue;
            }
            const auto fields = SplitCsvLine(line, sep);
            if (col_map_id == SIZE_MAX) {
                const auto it = std::ranges::find(fields, "map_id");
                if (it == fields.end()) {
                    break;
                }
                col_map_id = static_cast<size_t>(it - fields.begin());
                continue;
            }
            map_id = col_map_id < fields.size() ? std::strtoul(fields[col_map_id].c_str(), nullptr, 10) : 0;
        }
        farm_file_maps.push_back(map_id);
    }
    const auto current = in_explorable && !map_name.empty() ? CsvPathFor(current_map_id, map_name) : std::filesystem::path{};
    const auto preferred = picked.empty() ? current : picked;
    const auto found = std::ranges::find(farm_files, preferred);
    farm_file_pick = found == farm_files.end() ? 0 : static_cast<size_t>(found - farm_files.begin());
}

std::filesystem::path FarmLogger::FindShape(const uint32_t map_id) const
{
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(csv_folder / L"maps", ec)) {
        if (entry.path().extension() == L".json" && ShapeMapId(entry.path()) == map_id) {
            return entry.path();
        }
    }
    return {};
}

void FarmLogger::ExportMapShape(const bool overwrite)
{
    const auto* planes = GW::Map::GetPathingMap();
    if (!planes || !planes->size() || !current_map_id || !in_explorable) {
        shape_status = "Go to an explorable area first.";
        return;
    }
    const auto saved = FindShape(current_map_id);
    if (!overwrite && !saved.empty()) {
        return;
    }
    auto name = map_name_for == current_map_id ? WideToUtf8(map_name.c_str()) : std::string{};
    std::erase_if(name, [](const char c) { return c == '"' || c == '\\'; });
    const auto folder = csv_folder / L"maps";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto path = saved.empty() ? folder / CsvPathFor(current_map_id, map_name_for == current_map_id ? map_name : std::wstring{}).stem().concat(L".json") : saved;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        shape_status = "Could not write the map shape.";
        return;
    }
    out << "{\"map_id\":" << current_map_id << ",\"map_name\":\"" << name << "\",\"planes\":[";
    bool first_plane = true;
    for (const auto& plane : *planes) {
        out << (first_plane ? "" : ",") << "[";
        first_plane = false;
        for (uint32_t i = 0; i < plane.trapezoid_count; ++i) {
            const auto& t = plane.trapezoids[i];
            out << (i ? "," : "") << "[" << std::lround(t.XTL) << "," << std::lround(t.XTR) << "," << std::lround(t.YT) << ","
                << std::lround(t.XBL) << "," << std::lround(t.XBR) << "," << std::lround(t.YB) << "]";
        }
        out << "]";
    }
    out << "],\"portals\":[";
    ReadPortals();
    for (size_t i = 0; i < portals.size(); ++i) {
        out << (i ? "," : "") << "[" << std::lround(portals[i].x) << "," << std::lround(portals[i].y) << "]";
    }
    out << "]}";
    shape_status = "Saved the shape of " + (name.empty() ? "this map" : name) + ".";
}

void FarmLogger::ReadPortals()
{
    const auto* map_context = GW::GetMapContext();
    const auto* props = map_context && map_context->props ? &map_context->props->propArray : nullptr;
    if (!props || !props->size()) {
        return;
    }
    portals.clear();
    for (size_t i = 0; i < props->size(); ++i) {
        const auto* prop = (*props)[i];
        const auto* hash = prop && prop->model_info ? prop->model_info->model_file_name : nullptr;
        if (!hash || hash[0] <= 0xff || hash[1] <= 0xff) {
            continue;
        }
        const auto file_id = (hash[0] - 0xff00ffu) + static_cast<uint32_t>(hash[1]) * 0xff00u;
        if (file_id == 0x4e6b2 || file_id == 0x3c5ac || file_id == 0xa825) {
            portals.push_back({prop->position.x, prop->position.y});
        }
    }
    portals_for_map = current_map_id;
    portals_in_explorable = in_explorable;
    if (in_explorable) {
        GuessExits();
    }
}

void FarmLogger::GuessExits()
{
    pending_guesses.clear();
    const auto* map_context = GW::GetMapContext();
    const auto* here = GW::Map::GetMapInfo(static_cast<GW::Constants::MapID>(current_map_id));
    if (!map_context || !here || portals.empty()) {
        return;
    }
    const auto here_bounds = WorldMapBounds(*here);
    const auto anchor_x = here_bounds.x0 - map_context->start_pos.x / GAME_UNITS_PER_WORLD_MAP_UNIT;
    const auto anchor_y = here_bounds.y0 + map_context->end_pos.y / GAME_UNITS_PER_WORLD_MAP_UNIT + 1.f;
    std::vector<std::pair<uint32_t, const GW::AreaInfo*>> candidates;
    for (uint32_t id = 1; id < static_cast<uint32_t>(GW::Constants::MapID::Count); ++id) {
        const auto* info = GW::Map::GetMapInfo(static_cast<GW::Constants::MapID>(id));
        if (id != current_map_id && info && info->continent == here->continent && CanLeadTo(*info)) {
            candidates.emplace_back(id, info);
        }
    }
    std::vector<std::vector<uint32_t>> best_per_portal;
    for (const auto& portal : portals) {
        const auto wx = portal.x / GAME_UNITS_PER_WORLD_MAP_UNIT + anchor_x;
        const auto wy = -portal.y / GAME_UNITS_PER_WORLD_MAP_UNIT + anchor_y;
        auto nearest_town = MAX_TOWN_ICON_DISTANCE;
        uint32_t town_id = 0;
        std::vector<std::pair<float, uint32_t>> areas_inside;
        std::vector<std::pair<float, uint32_t>> areas_beside;
        for (const auto& [id, info] : candidates) {
            if (!IsTown(*info)) {
                if (const auto score = ScoreArea(*info, wx, wy); score.distance < FLT_MAX) {
                    (score.inside ? areas_inside : areas_beside).emplace_back(score.distance, id);
                }
                continue;
            }
            if (!info->x && !info->y) {
                continue;
            }
            if (const auto distance = std::hypot(wx - static_cast<float>(info->x), wy - static_cast<float>(info->y)); distance < nearest_town) {
                nearest_town = distance;
                town_id = id;
            }
        }
        auto& best = best_per_portal.emplace_back();
        if (town_id) {
            best.push_back(town_id);
            continue;
        }
        auto& areas = areas_inside.empty() ? areas_beside : areas_inside;
        std::ranges::sort(areas);
        for (const auto& [score, id] : areas) {
            if (score <= areas.front().first + SAME_SCORE_MARGIN) {
                best.push_back(id);
            }
        }
    }
    std::set<uint32_t> claimed;
    for (const auto& best : best_per_portal) {
        if (best.size() == 1) {
            claimed.insert(best.front());
        }
    }
    for (size_t i = 0; i < portals.size(); ++i) {
        auto best = best_per_portal[i];
        if (best.size() > 1) {
            std::erase_if(best, [&](const uint32_t id) { return claimed.contains(id); });
        }
        if (best.size() != 1) {
            continue;
        }
        const auto destination_id = best.front();
        const auto x = static_cast<int>(std::lround(portals[i].x));
        const auto y = static_cast<int>(std::lround(portals[i].y));
        if (const auto known = guess_names.find(destination_id); known != guess_names.end()) {
            ApplyGuess(current_map_id, x, y, known->second);
            continue;
        }
        pending_guesses.push_back({current_map_id, x, y, destination_id});
        wchar_t enc[8] = {};
        const auto* info = GW::Map::GetMapInfo(static_cast<GW::Constants::MapID>(destination_id));
        if (info && GW::UI::UInt32ToEncStr(info->name_id, enc, std::size(enc))) {
            ++outstanding_decodes;
            GW::UI::AsyncDecodeStr(enc, OnDecoded, reinterpret_cast<void*>(static_cast<uintptr_t>(destination_id) << DECODE_SLOT_BITS | DecodeGuessName));
        }
    }
}

void FarmLogger::ApplyGuess(const uint32_t map_id, const int x, const int y, const std::string& destination)
{
    if (destination.empty()) {
        return;
    }
    ChangeExits([&] {
        const auto known = std::ranges::find_if(exits, [&](const MapExit& e) {
            return e.map_id == map_id && std::abs(e.x - x) <= SAME_PORTAL_RANGE && std::abs(e.y - y) <= SAME_PORTAL_RANGE;
        });
        if (known == exits.end()) {
            exits.push_back({map_id, x, y, {}, destination});
            return true;
        }
        if (known->guess == destination) {
            return false;
        }
        known->guess = destination;
        return true;
    });
}

const GW::Vec2f* FarmLogger::NearestPortal(const float x, const float y, const float max_distance) const
{
    const GW::Vec2f* nearest = nullptr;
    auto best = max_distance;
    for (const auto& portal : portals) {
        const auto distance = std::hypot(x - portal.x, y - portal.y);
        if (distance < best) {
            best = distance;
            nearest = &portal;
        }
    }
    return nearest;
}

void FarmLogger::ParseExits(const std::string& content)
{
    exits.clear();
    const auto lines = SplitLines(content);
    for (size_t i = 1; i < lines.size(); ++i) {
        const auto fields = SplitCsvLine(lines[i], ';');
        const auto guess = fields.size() > 4 ? fields[4] : std::string{};
        if (fields.size() < 4 || (fields[3].empty() && guess.empty())) {
            continue;
        }
        exits.push_back({static_cast<uint32_t>(std::strtoul(fields[0].c_str(), nullptr, 10)), std::atoi(fields[1].c_str()),
            std::atoi(fields[2].c_str()), fields[3], guess, fields.size() > 5 && fields[5] == "1"});
    }
}

void FarmLogger::LoadExits()
{
    std::ifstream in(csv_folder / L"maps" / L"exits.csv", std::ios::binary);
    if (!in.is_open()) {
        return;
    }
    std::ostringstream text;
    text << in.rdbuf();
    ParseExits(text.str());
}

// Every game client edits this file, so each change starts from what is on disk instead of this client's copy.
bool FarmLogger::ChangeExits(const std::function<bool()>& change)
{
    const auto folder = csv_folder / L"maps";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto edit = [this, &change](std::string& content) {
        ParseExits(content);
        if (!change()) {
            return false;
        }
        content = "map_id;portal_x;portal_y;leads_to;world_map_guess;typed_by_hand\r\n";
        for (const auto& exit : exits) {
            content += std::to_string(exit.map_id) + ';' + std::to_string(exit.x) + ';' + std::to_string(exit.y) + ';' + CsvField(exit.destination, ';') + ';'
                       + CsvField(exit.guess, ';') + ';' + (exit.typed ? "1" : "") + "\r\n";
        }
        return true;
    };
    for (int attempt = 0; attempt < EXITS_LOCK_ATTEMPTS; ++attempt) {
        if (EditFileLocked(folder / L"exits.csv", edit)) {
            return true;
        }
        Sleep(EXITS_LOCK_WAIT_MS);
    }
    return false;
}

void FarmLogger::RecordExit(const uint32_t map_id, const GW::Vec2f& portal, const std::string& destination, const int same_range)
{
    if (!map_id || destination.empty()) {
        return;
    }
    const auto x = static_cast<int>(std::lround(portal.x));
    const auto y = static_cast<int>(std::lround(portal.y));
    ChangeExits([&] {
        const auto known = std::ranges::find_if(exits, [&](const MapExit& e) {
            return e.map_id == map_id && std::abs(e.x - x) <= same_range && std::abs(e.y - y) <= same_range;
        });
        if (known == exits.end()) {
            exits.push_back({map_id, x, y, destination});
            return true;
        }
        if (known->typed || known->destination == destination) {
            return false;
        }
        known->destination = destination;
        return true;
    });
}

void FarmLogger::RenameExit(const uint32_t map_id, const int x, const int y, std::string name)
{
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    auto found = false;
    const auto saved = ChangeExits([&] {
        const auto exit = std::ranges::find_if(exits, [&](const MapExit& e) { return e.map_id == map_id && e.x == x && e.y == y; });
        if (exit == exits.end()) {
            found = !name.empty();
            if (found) {
                exits.push_back({map_id, x, y, name, {}, true});
            }
            return found;
        }
        found = !name.empty() || !exit->guess.empty();
        if (!found) {
            return false;
        }
        exit->destination = name;
        exit->typed = !name.empty();
        return true;
    });
    exit_status = !saved  ? "Not saved: exits.csv is open in another program."
                  : !found ? "Not changed: this exit has no guess to go back to."
                  : name.empty() ? "Back to the world map guess."
                                 : "Saved: " + name;
}

void FarmLogger::DrawExitNames(const uint32_t map_id)
{
    if (!ImGui::CollapsingHeader("Exit names")) {
        return;
    }
    if (!exit_edit.active && (TIMER_DIFF(last_exits_load) >= EXITS_RELOAD_MS || listed_portals_for != map_id)) {
        last_exits_load = TIMER_INIT();
        LoadExits();
        listed_portals_for = map_id;
        listed_portals.clear();
        const auto shape = ReadWholeFile(FindShape(map_id));
        constexpr std::string_view key = "\"portals\":[";
        if (const auto at = shape.find(key); at != std::string::npos) {
            const char* p = shape.c_str() + at + key.size();
            while (*p == '[') {
                char* end = nullptr;
                const auto x = static_cast<int>(std::strtol(p + 1, &end, 10));
                const auto y = static_cast<int>(std::strtol(end + 1, &end, 10));
                listed_portals.emplace_back(x, y);
                p = end + 1;
                if (*p == ',') {
                    ++p;
                }
            }
        }
    }
    const auto on_this_map = [map_id](const MapExit& e) { return e.map_id == map_id; };
    std::vector<MapExit> shown_exits;
    std::ranges::copy_if(exits, std::back_inserter(shown_exits), on_this_map);
    for (const auto& [x, y] : listed_portals) {
        const auto named = std::ranges::any_of(shown_exits, [&](const MapExit& e) {
            return std::abs(e.x - x) <= SAME_PORTAL_RANGE && std::abs(e.y - y) <= SAME_PORTAL_RANGE;
        });
        if (!named) {
            shown_exits.push_back({map_id, x, y});
        }
    }
    if (shown_exits.empty()) {
        ImGui::TextDisabled("No portals known for this map yet: go there once with this plugin loaded.");
        return;
    }
    ImGui::TextDisabled("Type the right name and press Enter. Empty the box to go back to the guess. Then press Make farm page again.");
    if (ImGui::BeginTable("exit_names", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Position", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableSetupColumn("Leads to", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableHeadersRow();
        for (const auto& exit : shown_exits) {
            ImGui::PushID(exit.x);
            ImGui::PushID(exit.y);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d, %d", exit.x, exit.y);
            if (exit.map_id == current_map_id && have_player_pos && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%.0f away from you", std::hypot(static_cast<float>(exit.x) - player_x, static_cast<float>(exit.y) - player_y));
            }
            ImGui::TableNextColumn();
            const bool editing = exit_edit.active && exit_edit.map_id == map_id && exit_edit.x == exit.x && exit_edit.y == exit.y;
            char name[EXIT_NAME_SIZE];
            std::snprintf(name, sizeof(name), "%s", editing ? exit_edit.name.c_str() : (exit.destination.empty() ? exit.guess : exit.destination).c_str());
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputText("##name", name, sizeof(name));
            if (ImGui::IsItemActive()) {
                exit_edit = {true, map_id, exit.x, exit.y, name};
            }
            else if (editing) {
                exit_edit = {};
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                RenameExit(map_id, exit.x, exit.y, name);
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(exit.typed                              ? "typed by you"
                                   : !exit.destination.empty()             ? "walked through"
                                   : !exit.guess.empty()                   ? "map guess"
                                                                           : "no name yet");
            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!exit_status.empty()) {
        ImGui::TextDisabled("%s", exit_status.c_str());
    }
}

void FarmLogger::MakeFarmPage(const std::filesystem::path& csv_path)
{
    const auto file_name = WideToUtf8(csv_path.filename().wstring().c_str());
    std::ifstream csv(csv_path, std::ios::binary);
    if (!csv.is_open()) {
        farm_page_status = "Could not open " + file_name + ".";
        return;
    }
    std::string line;
    auto sep = csv_sep;
    std::vector<std::string> header;
    while (std::getline(csv, line)) {
        if (line.starts_with("sep=") && line.size() > 4) {
            sep = line[4];
            continue;
        }
        header = SplitCsvLine(line, sep);
        break;
    }
    constexpr std::string_view PAGE_COLUMNS[] = {"date", "time", "mode", "favor", "source", "name", "quantity", "value", "rarity", "item_type",
        "assigned_to", "dropped_by", "foe_agent_id", "foe_name", "foe_level", "foe_x", "foe_y", "req_value", "req_attribute", "damage_min",
        "damage_max", "item_id", "run_id"};
    const auto column = [&header](const std::string_view name) {
        const auto it = std::ranges::find(header, name);
        return it == header.end() ? SIZE_MAX : static_cast<size_t>(it - header.begin());
    };
    const auto col_map_name = column("map_name");
    const auto col_map_id = column("map_id");
    uint32_t page_map_id = 0;
    std::vector<size_t> page_columns;
    for (const auto name : PAGE_COLUMNS) {
        page_columns.push_back(column(name));
    }
    std::string page_name;
    std::string rows;
    size_t row_count = 0;
    while (std::getline(csv, line)) {
        const auto fields = SplitCsvLine(line, sep);
        if (fields.size() < 2) {
            continue;
        }
        if (page_name.empty() && col_map_name < fields.size()) {
            page_name = fields[col_map_name];
        }
        if (!page_map_id && col_map_id < fields.size()) {
            page_map_id = std::strtoul(fields[col_map_id].c_str(), nullptr, 10);
        }
        rows += row_count++ ? ",[" : "[";
        bool first = true;
        for (const auto at : page_columns) {
            rows += (first ? "" : ",") + JsonString(at < fields.size() ? fields[at] : std::string{});
            first = false;
        }
        rows += ']';
    }
    if (!row_count) {
        farm_page_status = "No drops logged in " + file_name + " yet.";
        return;
    }
    if (page_name.empty()) {
        page_name = WideToUtf8(csv_path.stem().wstring().c_str());
    }

    SYSTEMTIME now;
    GetLocalTime(&now);
    char generated[32];
    std::snprintf(generated, sizeof(generated), "%04d-%02d-%02d %02d:%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute);
    std::string columns;
    for (const auto name : PAGE_COLUMNS) {
        columns += (columns.empty() ? "" : ",") + JsonString(std::string(name));
    }
    const auto shape_path = page_map_id ? FindShape(page_map_id) : std::filesystem::path{};
    auto shape = shape_path.empty() ? std::string{} : ReadWholeFile(shape_path);
    if (shape.empty()) {
        shape = "null";
    }
    LoadExits();
    std::string exit_list;
    for (const auto& exit : exits) {
        if (exit.map_id != page_map_id) {
            continue;
        }
        const auto guessed = exit.destination.empty();
        exit_list += (exit_list.empty() ? "[" : ",[") + std::to_string(exit.x) + "," + std::to_string(exit.y) + "," + JsonString(guessed ? exit.guess : exit.destination)
                     + (guessed ? ",1]" : ",0]");
    }
    const auto data = "{\"name\":" + JsonString(page_name) + ",\"generated\":" + JsonString(generated) + ",\"map\":" + shape + ",\"exits\":[" + exit_list
                      + "],\"cols\":[" + columns + "],\"rows\":[" + rows + "]}";

    std::string page;
    for (const auto part : FARM_PAGE_TEMPLATE) {
        page += part;
    }
    const auto slot = page.find("__DATA__");
    if (slot == std::string::npos) {
        farm_page_status = "Internal error: page template is broken.";
        return;
    }
    page.replace(slot, 8, data);

    auto path = csv_path;
    path.replace_extension(L".html");
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out || !(out << page)) {
        farm_page_status = "Could not write " + WideToUtf8(path.filename().wstring().c_str()) + ".";
        return;
    }
    out.close();
    farm_page_status = "Made " + WideToUtf8(path.filename().wstring().c_str()) + " (" + std::to_string(row_count) + " drops).";
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void FarmLogger::WriteCsvLine(const FarmEvent& event)
{
    const auto& st = event.when;
    char date_buf[16];
    std::snprintf(date_buf, sizeof(date_buf), "%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
    const auto csv_path = CsvPathFor(event.map_id, event.map_name);

    const auto num = [](const auto value) { return std::to_string(value); };
    const auto num_or_empty = [](const uint32_t value) { return value ? std::to_string(value) : std::string(); };
    char time_buf[16];
    std::snprintf(time_buf, sizeof(time_buf), "%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    std::vector<std::string> fields = {date_buf, time_buf, num(event.map_id), WideToUtf8(event.map_name.c_str()), event.hard_mode ? "HM" : "NM", num(event.party_players), num(event.party_heroes), num(event.party_henchmen), event.source, FavorLabel(event.favor), event.name, num(event.quantity), num(event.value), event.rarity, event.assigned_to, event.dropper, event.reserved_for};

    if (const auto& foe = event.foe; foe.agent_id) {
        fields.insert(fields.end(), {num(foe.agent_id), foe.name, num(foe.level), num(foe.model), ProfessionLabel(foe.primary),
            ProfessionLabel(foe.secondary), foe.boss ? "1" : "0", num(std::lround(foe.x)), num(std::lround(foe.y)),
            foe.killer});
    }
    else {
        fields.resize(fields.size() + 10);
    }

    if (event.type == FarmEventType::Drop) {
        char dye_buf[32];
        std::snprintf(dye_buf, sizeof(dye_buf), "%u:%u/%u/%u/%u", event.dye.dye_tint,
            static_cast<uint32_t>(event.dye.dye1), static_cast<uint32_t>(event.dye.dye2),
            static_cast<uint32_t>(event.dye.dye3), static_cast<uint32_t>(event.dye.dye4));
        char interaction_buf[16];
        std::snprintf(interaction_buf, sizeof(interaction_buf), "0x%08X", event.interaction);
        fields.insert(fields.end(), {num(event.item_id), num(event.model_id), num(event.model_file_id),
            ItemTypeLabel(event.item_type), ProfessionLabel(event.profession), num_or_empty(event.req_value), event.req_attribute,
            event.damage_max ? num(event.damage_min) : "", num_or_empty(event.damage_max), event.damage_type,
            (event.interaction & 0x1) ? "1" : "0", (event.interaction & 0x80000) ? "1" : "0",
            (event.interaction & 0x08000000) ? "1" : "0",
            dye_buf, interaction_buf, num(event.item_formula), FormatRawMods(event.raw_mods)});
    }
    else {
        fields.push_back(event.type == FarmEventType::Gold ? num(event.item_id) : "");
        fields.resize(fields.size() + 16);
    }
    fields.push_back(event.run_id);

    std::string line;
    for (size_t i = 0; i < fields.size(); i++) {
        if (i) {
            line += csv_sep;
        }
        line += CsvField(fields[i], csv_sep);
    }
    // Excel locks a CSV it has open; keep the line and retry instead of losing the drop.
    unwritten_lines.emplace_back(csv_path, std::move(line));
    FlushCsvLines();
}

void FarmLogger::Update(float)
{
    in_explorable = GW::Map::GetInstanceType() == GW::Constants::InstanceType::Explorable;
    current_map_id = static_cast<uint32_t>(GW::Map::GetMapID());
    hard_mode = GW::PartyMgr::GetIsPartyInHardMode();
    party_players = GW::PartyMgr::GetPartyPlayerCount();
    party_heroes = GW::PartyMgr::GetPartyHeroCount();
    party_henchmen = GW::PartyMgr::GetPartyHenchmanCount();
    const auto map_loaded = GW::Map::GetIsMapLoaded();

    if (map_changed) {
        map_changed = false;
        left_through = {};
        if (portals_for_map && portals_in_explorable && have_player_pos && !player_dead) {
            if (const auto* portal = NearestPortal(player_x, player_y, LEAVE_PORTAL_RANGE)) {
                left_through = {portals_for_map, *portal};
            }
        }
        previous_map_id = portals_for_map;
        previous_map_name = map_name_for == portals_for_map && !map_name.empty() ? WideToUtf8(map_name.c_str()) : std::string{};
        portals.clear();
        portals_for_map = 0;
        arrival_checked = false;
        have_player_pos = false;
        player_dead = false;
    }

    if (current_map_id != map_name_for && map_loaded) {
        map_name_for = current_map_id;
        map_name.clear();
        wchar_t enc[8] = {};
        const auto* info = GW::Map::GetMapInfo(static_cast<GW::Constants::MapID>(current_map_id));
        if (info && GW::UI::UInt32ToEncStr(info->name_id, enc, std::size(enc))) {
            map_name_enc = enc;
            ++outstanding_decodes;
            GW::UI::AsyncDecodeStr(map_name_enc.c_str(), OnDecoded, reinterpret_cast<void*>(map_name_for << DECODE_SLOT_BITS | DecodeMapName));
        }
    }

    if (const auto* me = map_loaded ? GW::Agents::GetControlledCharacter() : nullptr) {
        player_x = me->pos.x;
        player_y = me->pos.y;
        have_player_pos = true;
    }
    if (map_loaded && portals_for_map != current_map_id) {
        ReadPortals();
    }
    if (left_through.map_id && map_name_for == current_map_id && !map_name.empty()) {
        if (left_through.map_id != current_map_id) {
            RecordExit(left_through.map_id, left_through.portal, WideToUtf8(map_name.c_str()));
        }
        left_through = {};
    }
    if (!arrival_checked && have_player_pos && portals_for_map == current_map_id) {
        arrival_checked = true;
        if (in_explorable && previous_map_id && previous_map_id != current_map_id) {
            if (const auto* portal = NearestPortal(player_x, player_y, ARRIVE_PORTAL_RANGE)) {
                RecordExit(current_map_id, *portal, previous_map_name);
            }
            else {
                // Some town portals are not portal props, so the spawn point stands in for them.
                RecordExit(current_map_id, {player_x, player_y}, previous_map_name, SPAWN_ENTRANCE_RANGE);
            }
        }
    }
    if (ShouldLog() && shape_checked_for != current_map_id && map_name_for == current_map_id && !map_name.empty()) {
        shape_checked_for = current_map_id;
        ExportMapShape(false);
    }

    const bool favor_stale = !favor_updated_at || TIMER_DIFF(favor_updated_at) >= FAVOR_STALE_MS;
    const bool favor_request_in_flight = favor_requested_at && TIMER_DIFF(favor_requested_at) < FAVOR_STALE_MS;
    if (logging_active && !terminating && GW::Map::GetIsMapLoaded() && favor_stale && !favor_request_in_flight) {
        favor_requested_at = TIMER_INIT();
        GW::Chat::SendChat('/', L"favor");
    }

    if (!unwritten_lines.empty() && TIMER_DIFF(last_flush_attempt) >= CSV_RETRY_MS) {
        FlushCsvLines();
    }

    MatchDropMessages();

    for (auto it = pending.begin(); it != pending.end();) {
        const auto age = TIMER_DIFF(it->created);
        if ((it->decodes_left == 0 && age >= MIN_PENDING_MS) || age >= MAX_PENDING_MS) {
            auto event = std::move(*it);
            it = pending.erase(it);
            Commit(std::move(event));
        }
        else {
            ++it;
        }
    }
}

void FarmLogger::Draw(IDirect3DDevice9*)
{
    if (!ImGui::Begin(Name(), GetVisiblePtr(), GetWinFlags())) {
        ImGui::End();
        return;
    }

    ImGui::Checkbox("Logging active", &logging_active);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Only for this game client, never saved: starts unchecked every launch.\n"
                          "Tick it on a single character in a multibox party to avoid duplicate lines.");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Include drops assigned to others", &log_others_drops);
    ImGui::SameLine();
    if (ImGui::Button("Reset session")) {
        ResetSession();
    }
    ImGui::SameLine();
    if (ImGui::Button("Open log folder")) {
        std::error_code ec;
        std::filesystem::create_directories(csv_folder, ec);
        ShellExecuteW(nullptr, L"open", csv_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::SameLine();
    if (ImGui::Button("Export map shape")) {
        ExportMapShape(true);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Saves the walkable area and the portals of the current map to maps\\<map name>.json, to draw the real map on the farm page.\n"
                          "Done automatically the first time you log on a map.");
    }
    if (!shape_status.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", shape_status.c_str());
    }

    const auto file_label = [](const std::filesystem::path& path) { return WideToUtf8(path.stem().wstring().c_str()); };
    const auto picked_label = farm_file_pick < farm_files.size() ? file_label(farm_files[farm_file_pick]) : std::string("no map log yet");
    ImGui::SetNextItemWidth(220.f);
    if (ImGui::BeginCombo("##farm_file", picked_label.c_str())) {
        if (ImGui::IsWindowAppearing()) {
            RefreshFarmFiles();
        }
        for (size_t i = 0; i < farm_files.size(); ++i) {
            if (ImGui::Selectable(file_label(farm_files[i]).c_str(), i == farm_file_pick)) {
                farm_file_pick = i;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Make farm page")) {
        RefreshFarmFiles();
        if (farm_file_pick < farm_files.size()) {
            MakeFarmPage(farm_files[farm_file_pick]);
        }
        else {
            farm_page_status = "No map log yet: farm with logging on first.";
        }
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Writes a web page next to the map's CSV and opens it: drop rates, foes, Favor of the Gods,\n"
                          "gold items and where the drops came from.");
    }
    if (!farm_page_status.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", farm_page_status.c_str());
    }
    const auto picked_map = farm_file_pick < farm_file_maps.size() && farm_file_maps[farm_file_pick] ? farm_file_maps[farm_file_pick] : current_map_id;
    DrawExitNames(picked_map);

    switch (favor) {
        case FavorState::Active:
            if (favor_minutes) {
                ImGui::TextColored(ImVec4(0.4f, 1.f, 0.4f, 1.f), "Favor of the Gods: active (%u min left)", favor_minutes);
            }
            else {
                ImGui::TextColored(ImVec4(0.4f, 1.f, 0.4f, 1.f), "Favor of the Gods: active");
            }
            break;
        case FavorState::Inactive:
            ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "Favor of the Gods: none");
            break;
        case FavorState::Unknown:
            ImGui::TextDisabled("Favor of the Gods: unknown yet");
            break;
    }
    if (logging_active && !in_explorable) {
        ImGui::SameLine();
        ImGui::TextDisabled("- waiting for an explorable area...");
    }
    if (!unwritten_lines.empty()) {
        ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f),
            "%zu line(s) waiting: the log file is open in another program (Excel?). They are saved as soon as it is closed.",
            unwritten_lines.size());
    }

    const auto minutes = static_cast<double>(TIMER_DIFF(session.start)) / 60000.0;
    ImGui::Text("Session: %.1f min - %u kill(s) (%u boss) - %u drop(s) (%u for me, %u from a foe, %u from a chest) - %u gold dropped",
        minutes, session.kills, session.bosses, session.drops, session.drops_for_me, session.drops_from_foes,
        session.drops_from_chests, session.gold);
    ImGui::TextDisabled("Drop chat messages: %u seen, %u not matched to an item on the ground", drop_messages_seen,
        drop_messages_unmatched);
    bool first = true;
    for (const auto& [rarity, count] : session.drops_by_rarity) {
        if (!first) {
            ImGui::SameLine();
        }
        first = false;
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RarityColor(rarity)), "%s: %u", rarity.c_str(), count);
    }

    if (ImGui::BeginTable("farm_events", 9, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, -1))) {
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn("Event", ImGuiTableColumnFlags_WidthFixed, 40.0f);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableSetupColumn("Qty", ImGuiTableColumnFlags_WidthFixed, 40.0f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn("For", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableSetupColumn("Favor", ImGuiTableColumnFlags_WidthFixed, 45.0f);
        ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed, 35.0f);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        for (auto it = recent.rbegin(); it != recent.rend(); ++it) {
            const auto& event = *it;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%02d:%02d:%02d", event.when.wHour, event.when.wMinute, event.when.wSecond);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(EventTypeLabel(event.type));
            ImGui::TableNextColumn();
            if (event.type == FarmEventType::Drop) {
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RarityColor(event.rarity)), "%s", event.name.c_str());
                if (ImGui::IsItemHovered() && !event.info.empty()) {
                    ImGui::SetTooltip("%s\nmodel %u - %s", event.info.c_str(), event.model_id, FormatRawMods(event.raw_mods).c_str());
                }
            }
            else {
                ImGui::TextUnformatted(event.name.c_str());
            }
            ImGui::TableNextColumn();
            const auto& foe = event.foe;
            if (event.type == FarmEventType::Kill) {
                ImGui::Text("lvl %u %s/%s%s - by %s", foe.level, ProfessionLabel(foe.primary), ProfessionLabel(foe.secondary),
                    foe.boss ? " BOSS" : "", foe.killer.empty() ? "?" : foe.killer.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("agent %u, model %u", foe.agent_id, foe.model);
                }
            }
            else {
                std::string details;
                if (event.req_value) {
                    details = std::to_string(event.req_value) + " " + event.req_attribute;
                }
                if (event.damage_max) {
                    details += (details.empty() ? "" : ", ") + std::to_string(event.damage_min) + "-" + std::to_string(event.damage_max);
                    if (!event.damage_type.empty()) {
                        details += " " + event.damage_type;
                    }
                }
                if (!event.dropper.empty()) {
                    details += (details.empty() ? "from " : " - from ") + event.dropper;
                }
                ImGui::TextUnformatted(details.c_str());
            }
            ImGui::TableNextColumn();
            ImGui::Text("%u", event.quantity);
            ImGui::TableNextColumn();
            ImGui::Text("%u", event.value);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(event.assigned_to.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FavorLabel(event.favor));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(event.hard_mode ? "HM" : "NM");
        }
        ImGui::EndTable();
    }

    ImGui::End();
}
