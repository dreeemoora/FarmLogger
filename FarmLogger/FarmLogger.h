#pragma once

#include <ToolboxUIPlugin.h>

#include <Windows.h>

#include <cstdint>
#include <ctime>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <GWCA/GameContainers/GamePos.h>
#include <GWCA/GameEntities/Item.h>

enum class FarmEventType : uint8_t {
    Kill,
    Drop,
    Gold,
};

enum class FavorState : uint8_t {
    Unknown,
    Active,
    Inactive,
};

struct FoeInfo {
    uint32_t agent_id = 0;
    std::string name;
    uint32_t level = 0;
    uint32_t model = 0;
    uint32_t primary = 0;
    uint32_t secondary = 0;
    bool boss = false;
    float x = 0.f;
    float y = 0.f;
    uint32_t killer_agent_id = 0;
    std::string killer;
};

struct FarmEvent {
    uintptr_t id = 0;
    FarmEventType type = FarmEventType::Kill;
    SYSTEMTIME when = {};
    clock_t created = 0;
    uint32_t map_id = 0;
    std::wstring map_name;
    std::string run_id;
    bool hard_mode = false;
    uint32_t party_players = 0;
    uint32_t party_heroes = 0;
    uint32_t party_henchmen = 0;
    FavorState favor = FavorState::Unknown;
    uint32_t favor_minutes = 0;

    // Owned copies: the agent/item behind the original pointers can be gone before GW finishes decoding.
    std::wstring enc_name;
    std::wstring enc_info;
    std::wstring enc_killer;
    std::wstring enc_item_name;
    std::wstring enc_dropper;
    std::string name;
    std::string info;
    std::string rarity;
    uint32_t decodes_left = 0;

    uint32_t quantity = 1;
    uint32_t value = 0;
    std::string assigned_to;

    FoeInfo foe;
    bool linked_to_chat = false;
    bool near_chest = false;
    std::string source;
    std::string dropper;
    std::string reserved_for;

    uint32_t item_id = 0;
    uint32_t model_id = 0;
    uint32_t model_file_id = 0;
    uint32_t item_type = 0;
    uint32_t profession = 0;
    uint32_t interaction = 0;
    uint32_t item_formula = 0;
    GW::DyeInfo dye = {};
    bool customized = false;
    uint32_t req_value = 0;
    std::string req_attribute;
    uint32_t damage_min = 0;
    uint32_t damage_max = 0;
    std::string damage_type;
    std::vector<GW::ItemModifier> raw_mods;
};

class FarmLogger : public ToolboxUIPlugin {
public:
    FarmLogger() = default;
    ~FarmLogger() override = default;

    const char* Name() const override { return "Farm Logger"; }

    void Initialize(ImGuiContext* ctx, ImGuiAllocFns allocator_fns, HMODULE toolbox_dll) override;
    void SignalTerminate() override;
    bool CanTerminate() override;
    void LoadSettings(const wchar_t* folder) override;
    void SaveSettings(const wchar_t* folder) override;
    void Update(float delta) override;
    void Draw(IDirect3DDevice9* device) override;

    void OnAgentStateChanged(uint32_t agent_id, bool dead);
    void OnAgentDamaged(uint32_t target_id, uint32_t cause_id);
    void OnItemDropped(uint32_t item_id, const GW::Vec2f& pos);
    void OnGadgetInteract(uint32_t agent_id);
    void OnItemOwnerChanged(uint32_t item_id, uint32_t owner_agent_id);
    void OnItemIdReused(uint32_t item_id);
    void OnMapLoaded();
    void OnStringDecoded(uintptr_t param, const wchar_t* decoded);
    bool OnChatMessage(const wchar_t* message);
    void OnDropMessage(const wchar_t* message);

private:
    bool ShouldLog() const { return logging_active && in_explorable && !terminating; }
    void UpdateRunId();
    FarmEvent MakeEvent(FarmEventType type);
    void QueueForDecode(FarmEvent&& event);
    FarmEvent* FindEvent(uintptr_t event_id);
    const FarmEvent* FindLatestKill(const std::wstring& enc_name, const std::string& name, clock_t not_after) const;
    bool IsNearChest(const GW::Vec2f& pos);
    void MatchDropMessages();
    void Commit(FarmEvent&& event);
    void WriteCsvLine(const FarmEvent& event);
    bool AppendCsvLines(const std::filesystem::path& csv_path, const std::vector<std::string>& lines);
    void FlushCsvLines();
    void ResetSession();
    std::filesystem::path CsvPathFor(uint32_t map_id, const std::wstring& name) const;
    void RefreshFarmFiles();
    void MakeFarmPage(const std::filesystem::path& csv_path);
    std::filesystem::path FindShape(uint32_t map_id) const;
    void ExportMapShape(bool overwrite);
    void ReadPortals();
    void GuessExits();
    void ApplyGuess(uint32_t map_id, int x, int y, const std::string& destination);
    const GW::Vec2f* NearestPortal(float x, float y, float max_distance) const;
    void ParseExits(const std::string& content);
    void LoadExits();
    bool ChangeExits(const std::function<bool()>& change);
    void RecordExit(uint32_t map_id, const GW::Vec2f& portal, const std::string& destination, int same_range = 300);
    void RenameExit(uint32_t map_id, int x, int y, std::string name);
    void DrawExitNames(uint32_t map_id);

    std::filesystem::path csv_folder;
    std::unordered_set<std::wstring> csv_headers_checked;
    char csv_sep = ',';
    std::string csv_header;
    std::vector<std::pair<std::filesystem::path, std::string>> unwritten_lines;
    clock_t last_flush_attempt = 0;
    std::vector<std::filesystem::path> farm_files;
    std::vector<uint32_t> farm_file_maps;
    size_t farm_file_pick = 0;
    std::string farm_page_status;
    std::string shape_status;
    uint32_t shape_checked_for = 0;

    struct MapExit {
        uint32_t map_id = 0;
        int x = 0;
        int y = 0;
        std::string destination;
        std::string guess;
        bool typed = false;
    };
    struct ExitEdit {
        bool active = false;
        uint32_t map_id = 0;
        int x = 0;
        int y = 0;
        std::string name;
    } exit_edit;
    std::string exit_status;
    bool run_id_stale = true;
    uint32_t run_map_id = 0;
    std::time_t run_entered = 0;
    std::string run_id;
    clock_t last_exits_load = 0;
    std::vector<MapExit> exits;
    uint32_t listed_portals_for = 0;
    std::vector<std::pair<int, int>> listed_portals;
    struct PendingGuess {
        uint32_t map_id = 0;
        int x = 0;
        int y = 0;
        uint32_t destination_id = 0;
    };
    std::vector<PendingGuess> pending_guesses;
    std::map<uint32_t, std::string> guess_names;
    std::vector<GW::Vec2f> portals;
    uint32_t portals_for_map = 0;
    bool portals_in_explorable = false;
    struct LeftThroughPortal {
        uint32_t map_id = 0;
        GW::Vec2f portal;
    } left_through;
    uint32_t previous_map_id = 0;
    std::string previous_map_name;
    bool arrival_checked = true;
    bool map_changed = false;
    float player_x = 0.f;
    float player_y = 0.f;
    bool have_player_pos = false;
    bool player_dead = false;

    bool logging_active = false;
    bool log_others_drops = true;

    // Cached in Update() so packet callbacks never call GW::Map:: mid packet processing.
    bool in_explorable = false;
    uint32_t current_map_id = 0;
    bool hard_mode = false;
    uint32_t party_players = 0;
    uint32_t party_heroes = 0;
    uint32_t party_henchmen = 0;
    uintptr_t map_name_for = 0;
    std::wstring map_name;
    std::wstring map_name_enc;

    FavorState favor = FavorState::Unknown;
    uint32_t favor_minutes = 0;
    clock_t favor_updated_at = 0;
    clock_t favor_requested_at = 0;

    bool terminating = false;
    clock_t terminate_requested_at = 0;
    uint32_t outstanding_decodes = 0;

    uintptr_t next_event_id = 1;
    std::deque<FarmEvent> pending;
    std::deque<FarmEvent> recent;
    std::deque<FarmEvent> recent_kills;

    struct DropMessage {
        uintptr_t id = 0;
        clock_t time = 0;
        std::wstring enc_dropper;
        std::wstring enc_item;
        std::string item_name;
        std::string dropper_name;
        std::string reserved_for;
    };
    std::deque<DropMessage> drop_messages;

    struct ChestMessage {
        uintptr_t id = 0;
        clock_t time = 0;
        std::wstring message;
        std::string decoded;
        std::string reserved_for;
    };
    std::deque<ChestMessage> chest_messages;
    uint32_t drop_messages_seen = 0;
    uint32_t drop_messages_unmatched = 0;
    uint32_t last_gadget_interact = 0;
    clock_t last_gadget_interact_at = 0;
    std::unordered_set<uint32_t> chest_gadgets;

    std::unordered_set<uint32_t> dead_agents;
    std::unordered_set<uint32_t> seen_items;
    std::unordered_map<uint32_t, uint32_t> item_owners;
    std::unordered_map<uint32_t, uint32_t> last_hitter;

    struct SessionStats {
        clock_t start = 0;
        uint32_t kills = 0;
        uint32_t bosses = 0;
        uint32_t drops = 0;
        uint32_t drops_for_me = 0;
        uint32_t drops_from_foes = 0;
        uint32_t drops_from_chests = 0;
        uint32_t gold = 0;
        std::unordered_map<std::string, uint32_t> drops_by_rarity;
    } session;
};
