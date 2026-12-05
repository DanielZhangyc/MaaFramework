#include "FineWineBridgeUnit.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <vector>

#include "MaaUtils/Logger.h"

MAA_CTRL_UNIT_NS_BEGIN

namespace
{

constexpr int kVkShift = 0xA0; // VK_LSHIFT

bool env_is_truthy(const char* name)
{
    const char* val = std::getenv(name);
    if (!val || val[0] == '\0') {
        return false;
    }
    std::string s(val);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s == "1" || s == "true" || s == "yes" || s == "on";
}

bool contains_icase(std::string_view haystack, std::string_view needle)
{
    if (needle.empty()) {
        return true;
    }
    std::string h(haystack);
    std::string n(needle);
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

bool is_endfield_window(const fw_window_info_t& w)
{
    const std::string_view pname(w.process_name);
    const std::string_view title(w.title);
    return contains_icase(pname, "endfield") || contains_icase(title, "endfield") || title.find("\xE7\xBB\x88\xE6\x9C\xAB\xE5\x9C\xB0") != std::string_view::npos;
}

int window_selection_tier(const fw_window_info_t& w)
{
    int tier = 0;
    if (w.visible && w.cg_wid != 0) {
        tier = 3;
    }
    else if (w.visible) {
        tier = 2;
    }
    else if (w.cg_wid != 0) {
        tier = 1;
    }
    if (is_endfield_window(w)) {
        tier += 10;
    }
    return tier;
}

std::vector<std::string> candidate_automation_dirs(uint32_t window_id)
{
    std::vector<std::string> dirs;
    auto push_unique = [&dirs](const std::string& d) {
        if (d.empty()) {
            return;
        }
        if (std::find(dirs.begin(), dirs.end(), d) == dirs.end()) {
            dirs.push_back(d);
        }
    };

    if (const char* env_dir = std::getenv("FINEWINE_AUTOMATION_DIR"); env_dir && env_dir[0] != '\0') {
        push_unique(env_dir);
    }

    // Only probe conventional fallback directories when matching a concrete CGWindowID
    // (e.g., GUI app launched from Finder without inherited shell env). When window_id == 0,
    // require explicit FINEWINE_AUTOMATION_DIR so unconfigured environments stay deterministic.
    if (window_id != 0 && dirs.empty()) {
        std::error_code ec;
        std::filesystem::path uid_dir("/tmp/fw-" + std::to_string(static_cast<unsigned long>(::getuid())));
        if (std::filesystem::is_directory(uid_dir, ec)) {
            push_unique(uid_dir.string());
        }
        if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            auto pinion_dir = std::filesystem::path(home) / "Library" / "Caches" / "Pinion" / "automation";
            if (std::filesystem::is_directory(pinion_dir, ec)) {
                push_unique(pinion_dir.string());
            }
        }
        std::filesystem::path tmp_dir("/tmp/finewine-auto");
        if (std::filesystem::is_directory(tmp_dir, ec)) {
            push_unique(tmp_dir.string());
        }
    }

    return dirs;
}

struct AsciiVkMapping
{
    int vk = 0;
    bool shift = false;
};

std::optional<AsciiVkMapping> ascii_to_vk(unsigned char ch)
{
    if (ch >= 'a' && ch <= 'z') {
        return AsciiVkMapping { static_cast<int>('A' + (ch - 'a')), false };
    }
    if (ch >= 'A' && ch <= 'Z') {
        return AsciiVkMapping { static_cast<int>(ch), true };
    }
    if (ch >= '0' && ch <= '9') {
        return AsciiVkMapping { static_cast<int>(ch), false };
    }
    switch (ch) {
    case ' ':
        return AsciiVkMapping { 0x20, false }; // VK_SPACE
    case '\t':
        return AsciiVkMapping { 0x09, false }; // VK_TAB
    case '\r':
    case '\n':
        return AsciiVkMapping { 0x0D, false }; // VK_RETURN
    case '-':
        return AsciiVkMapping { 0xBD, false }; // VK_OEM_MINUS
    case '_':
        return AsciiVkMapping { 0xBD, true };
    case '=':
        return AsciiVkMapping { 0xBB, false }; // VK_OEM_PLUS
    case '+':
        return AsciiVkMapping { 0xBB, true };
    case '[':
        return AsciiVkMapping { 0xDB, false }; // VK_OEM_4
    case '{':
        return AsciiVkMapping { 0xDB, true };
    case ']':
        return AsciiVkMapping { 0xDD, false }; // VK_OEM_6
    case '}':
        return AsciiVkMapping { 0xDD, true };
    case '\\':
        return AsciiVkMapping { 0xDC, false }; // VK_OEM_5
    case '|':
        return AsciiVkMapping { 0xDC, true };
    case ';':
        return AsciiVkMapping { 0xBA, false }; // VK_OEM_1
    case ':':
        return AsciiVkMapping { 0xBA, true };
    case '\'':
        return AsciiVkMapping { 0xDE, false }; // VK_OEM_7
    case '"':
        return AsciiVkMapping { 0xDE, true };
    case ',':
        return AsciiVkMapping { 0xBC, false }; // VK_OEM_COMMA
    case '<':
        return AsciiVkMapping { 0xBC, true };
    case '.':
        return AsciiVkMapping { 0xBE, false }; // VK_OEM_PERIOD
    case '>':
        return AsciiVkMapping { 0xBE, true };
    case '/':
        return AsciiVkMapping { 0xBF, false }; // VK_OEM_2
    case '?':
        return AsciiVkMapping { 0xBF, true };
    case '`':
        return AsciiVkMapping { 0xC0, false }; // VK_OEM_3
    case '~':
        return AsciiVkMapping { 0xC0, true };
    case '!':
        return AsciiVkMapping { '1', true };
    case '@':
        return AsciiVkMapping { '2', true };
    case '#':
        return AsciiVkMapping { '3', true };
    case '$':
        return AsciiVkMapping { '4', true };
    case '%':
        return AsciiVkMapping { '5', true };
    case '^':
        return AsciiVkMapping { '6', true };
    case '&':
        return AsciiVkMapping { '7', true };
    case '*':
        return AsciiVkMapping { '8', true };
    case '(':
        return AsciiVkMapping { '9', true };
    case ')':
        return AsciiVkMapping { '0', true };
    default:
        return std::nullopt;
    }
}

} // namespace

FineWineSession::~FineWineSession()
{
    disconnect();
}

void FineWineSession::disconnect() noexcept
{
    std::lock_guard lock(mutex_);
    connected_ = false;
    if (bridge_) {
        fw_disconnect(bridge_);
        bridge_ = nullptr;
    }
    std::memset(&win_info_, 0, sizeof(win_info_));
}

bool FineWineSession::connected() const
{
    std::lock_guard lock(mutex_);
    return connected_ && bridge_ != nullptr;
}

std::string FineWineSession::uuid() const
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return { };
    }
    return "finewine:" + std::to_string(win_info_.pid) + ":" + std::to_string(win_info_.wid);
}

json::object FineWineSession::info_json() const
{
    std::lock_guard lock(mutex_);
    json::object obj;
    obj["backend"] = "finewine";
    obj["fw_connected"] = connected_ && bridge_ != nullptr;
    if (bridge_) {
        obj["fw_wid"] = static_cast<uint64_t>(win_info_.wid);
        obj["fw_cg_wid"] = static_cast<uint64_t>(win_info_.cg_wid);
        obj["fw_pid"] = static_cast<int64_t>(win_info_.pid);
        obj["fw_process_name"] = std::string(win_info_.process_name);
        obj["fw_title"] = std::string(win_info_.title);
        obj["fw_retina_on"] = win_info_.retina_on;
        obj["fw_backing_scale"] = win_info_.backing_scale;
        obj["fw_wine_client_w"] = static_cast<int64_t>(win_info_.wine_client_w);
        obj["fw_wine_client_h"] = static_cast<int64_t>(win_info_.wine_client_h);
    }
    return obj;
}

int FineWineSession::contact_to_button(int contact) noexcept
{
    switch (contact) {
    case 0:
        return FW_MOUSE_LEFT;
    case 1:
        return FW_MOUSE_RIGHT;
    case 2:
        return FW_MOUSE_MIDDLE;
    case 3:
        return FW_MOUSE_X1;
    case 4:
        return FW_MOUSE_X2;
    default:
        return -1;
    }
}

bool FineWineSession::is_disconnect_error(int rc) noexcept
{
    return rc == FW_ERR_NOT_CONNECTED || rc == FW_ERR_SOCKET_IO;
}

void FineWineSession::handle_status_locked(const char* op, int rc)
{
    if (rc == FW_OK) {
        return;
    }
    const char* err_msg = bridge_ ? fw_last_error(bridge_) : nullptr;
    LogError << "FineWine" << op << "failed:" << VAR(rc) << fw_strerror(rc) << (err_msg ? err_msg : "");
    if (is_disconnect_error(rc)) {
        connected_ = false;
    }
}

bool FineWineSession::try_connect(
    uint32_t window_id,
    MaaMacOSScreencapMethod screencap_method,
    MaaMacOSInputMethod input_method,
    bool& matched_finewine)
{
    matched_finewine = false;
    disconnect();

    if (env_is_truthy("FINEWINE_DISABLE")) {
        return false;
    }

    // Keep MacOS-Front (GlobalEvent) on the native macOS path unless explicitly requested.
    if (input_method == MaaMacOSInputMethod_GlobalEvent && !env_is_truthy("FINEWINE_FORCE")) {
        return false;
    }

    const uint32_t abi = fw_abi_version();
    if (abi != FW_BRIDGE_ABI_VERSION) {
        LogError << "FineWine bridge ABI mismatch:" << VAR(abi) << VAR(FW_BRIDGE_ABI_VERSION);
        return false;
    }

    const auto dirs = candidate_automation_dirs(window_id);
    if (dirs.empty()) {
        return false;
    }

    std::vector<fw_window_info_t> discovered;
    for (const auto& dir : dirs) {
        std::array<fw_window_info_t, 64> batch { };
        const int count = fw_discover_windows(dir.c_str(), batch.data(), static_cast<int>(batch.size()));
        if (count < 0) {
            LogWarn << "fw_discover_windows failed for" << dir << ":" << VAR(count) << fw_strerror(count);
            continue;
        }
        for (int i = 0; i < count; ++i) {
            discovered.push_back(batch[static_cast<size_t>(i)]);
        }
    }

    if (discovered.empty()) {
        return false;
    }

    const fw_window_info_t* selected = nullptr;
    if (window_id != 0) {
        // Primary match: exact CGWindowID returned by MaaToolkit DesktopWindowMacOSFinder.
        for (const auto& w : discovered) {
            if (w.cg_wid == window_id) {
                selected = &w;
                break;
            }
        }
        // Secondary match: Wine internal wid cast to uint32_t (if caller passed wid directly).
        if (!selected) {
            for (const auto& w : discovered) {
                if (w.wid == static_cast<uint64_t>(window_id)) {
                    selected = &w;
                    break;
                }
            }
        }
        if (!selected) {
            // Target window_id belongs to a non-FineWine macOS window; let native backend handle it.
            return false;
        }
    }
    else {
        const char* env_proc = std::getenv("FINEWINE_PROCESS_NAME");
        const char* env_title = std::getenv("FINEWINE_WINDOW_TITLE");
        int best_tier = -1;
        double best_area = -1.0;

        for (const auto& w : discovered) {
            if (env_proc && env_proc[0] != '\0' && !contains_icase(w.process_name, env_proc)) {
                continue;
            }
            if (env_title && env_title[0] != '\0' && !contains_icase(w.title, env_title)) {
                continue;
            }
            const int tier = window_selection_tier(w);
            const double area = w.client_w * w.client_h;
            if (tier > best_tier || (tier == best_tier && area > best_area)) {
                best_tier = tier;
                best_area = area;
                selected = &w;
            }
        }
        if (!selected) {
            return false;
        }
    }

    matched_finewine = true;

    uint32_t flags = FW_CONNECT_DEFAULT;
    if (screencap_method == MaaMacOSScreencapMethod_None) {
        flags |= FW_CONNECT_NO_SCREENCAP;
    }
    if (env_is_truthy("FINEWINE_CAPTURE_1X")) {
        flags |= FW_CONNECT_CAPTURE_1X_NON_RETINA;
    }

    int status = FW_OK;
    fw_bridge_t* handle = fw_connect_ex(selected->sock_path, selected->wid, flags, &status);
    if (!handle) {
        LogError << "fw_connect_ex failed:" << VAR(status) << fw_strerror(status) << VAR(selected->sock_path) << VAR(selected->wid)
                 << VAR(selected->cg_wid) << VAR(selected->process_name);
        return false;
    }

    fw_window_info_t fresh_info = *selected;
    if (fw_get_window_info(handle, &fresh_info) != FW_OK) {
        fresh_info = *selected;
    }

    std::lock_guard lock(mutex_);
    bridge_ = handle;
    win_info_ = fresh_info;
    connected_ = true;
    last_touch_.fill(TouchPoint { });

    LogInfo << "FineWineSession connected:" << VAR(win_info_.pid) << VAR(win_info_.wid) << VAR(win_info_.cg_wid)
            << VAR(win_info_.process_name) << VAR(win_info_.title) << VAR(win_info_.client_w) << VAR(win_info_.client_h)
            << VAR(win_info_.backing_scale) << VAR(win_info_.retina_on);
    return true;
}

std::optional<cv::Mat> FineWineSession::screencap()
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        LogError << "FineWineSession::screencap called while disconnected";
        return std::nullopt;
    }

    uint8_t* buf = nullptr;
    int width = 0;
    int height = 0;
    int stride = 0;
    fw_frame_stats_t stats { };

    const int rc = fw_screencap_bgr(bridge_, &buf, &width, &height, &stride, &stats);
    if (rc != FW_OK || !buf || width <= 0 || height <= 0 || stride < width * 3) {
        if (buf) {
            fw_free_frame(buf);
        }
        handle_status_locked("fw_screencap_bgr", rc != FW_OK ? rc : FW_ERR_CONVERT_FAILED);
        return std::nullopt;
    }

    cv::Mat out;
    cv::Mat view(height, width, CV_8UC3, buf, static_cast<size_t>(stride));
    view.copyTo(out);
    fw_free_frame(buf);

    return out;
}

bool FineWineSession::click(int x, int y)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    last_touch_[FW_MOUSE_LEFT] = TouchPoint { x, y };
    const int rc = fw_click(bridge_, x, y, FW_MOUSE_LEFT);
    handle_status_locked("fw_click", rc);
    return rc == FW_OK;
}

bool FineWineSession::swipe(int x1, int y1, int x2, int y2, int duration)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const int safe_duration = std::max(duration, 1);
    last_touch_[FW_MOUSE_LEFT] = TouchPoint { x2, y2 };
    const int rc = fw_drag_interpolated(bridge_, x1, y1, x2, y2, safe_duration, 2, FW_MOUSE_LEFT);
    handle_status_locked("fw_drag_interpolated", rc);
    return rc == FW_OK;
}

bool FineWineSession::touch_down(int contact, int x, int y, int pressure)
{
    (void)pressure;
    const int btn = contact_to_button(contact);
    if (btn < 0) {
        LogError << "FineWineSession::touch_down contact out of range" << VAR(contact);
        return false;
    }

    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    last_touch_[static_cast<size_t>(btn)] = TouchPoint { x, y };
    const int rc = fw_mouse_down(bridge_, x, y, btn);
    handle_status_locked("fw_mouse_down", rc);
    return rc == FW_OK;
}

bool FineWineSession::touch_move(int contact, int x, int y, int pressure)
{
    (void)pressure;
    const int btn = contact_to_button(contact);
    if (btn < 0) {
        LogError << "FineWineSession::touch_move contact out of range" << VAR(contact);
        return false;
    }

    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    last_touch_[static_cast<size_t>(btn)] = TouchPoint { x, y };
    const int rc = fw_mouse_move(bridge_, x, y);
    handle_status_locked("fw_mouse_move", rc);
    return rc == FW_OK;
}

bool FineWineSession::touch_up(int contact)
{
    const int btn = contact_to_button(contact);
    if (btn < 0) {
        LogError << "FineWineSession::touch_up contact out of range" << VAR(contact);
        return false;
    }

    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const TouchPoint pos = last_touch_[static_cast<size_t>(btn)];
    const int rc = fw_mouse_up(bridge_, pos.x, pos.y, btn);
    handle_status_locked("fw_mouse_up", rc);
    return rc == FW_OK;
}

bool FineWineSession::relative_move(int dx, int dy)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    // Raw unscaled delta directly forwarded to winemac.drv RawInput (do NOT scale by Retina factor).
    const int rc = fw_mouse_move_rel(bridge_, dx, dy);
    handle_status_locked("fw_mouse_move_rel", rc);
    return rc == FW_OK;
}

bool FineWineSession::click_key(int key)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const int rc = fw_key_press(bridge_, key, 50);
    handle_status_locked("fw_key_press", rc);
    return rc == FW_OK;
}

bool FineWineSession::key_down(int key)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const int rc = fw_key_down(bridge_, key);
    handle_status_locked("fw_key_down", rc);
    return rc == FW_OK;
}

bool FineWineSession::key_up(int key)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const int rc = fw_key_up(bridge_, key);
    handle_status_locked("fw_key_up", rc);
    return rc == FW_OK;
}

bool FineWineSession::scroll(int dx, int dy)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }
    const int rc = fw_scroll(bridge_, dx, dy);
    handle_status_locked("fw_scroll", rc);
    return rc == FW_OK;
}

bool FineWineSession::input_text(const std::string& text)
{
    std::lock_guard lock(mutex_);
    if (!connected_ || !bridge_) {
        return false;
    }

    for (unsigned char ch : text) {
        auto mapped = ascii_to_vk(ch);
        if (!mapped) {
            LogWarn << "FineWineSession::input_text skipping unsupported character code" << static_cast<int>(ch);
            continue;
        }
        if (mapped->shift) {
            int rc = fw_key_down(bridge_, kVkShift);
            if (rc != FW_OK) {
                handle_status_locked("fw_key_down(shift)", rc);
                return false;
            }
        }
        int rc = fw_key_press(bridge_, mapped->vk, 15);
        if (mapped->shift) {
            int up_rc = fw_key_up(bridge_, kVkShift);
            if (rc == FW_OK && up_rc != FW_OK) {
                rc = up_rc;
            }
        }
        if (rc != FW_OK) {
            handle_status_locked("fw_key_press(text)", rc);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

std::optional<cv::Mat> FineWineScreencap::screencap()
{
    return session_ ? session_->screencap() : std::nullopt;
}

MaaControllerFeature FineWineInput::get_features() const
{
    return MaaControllerFeature_UseMouseDownAndUpInsteadOfClick | MaaControllerFeature_UseKeyboardDownAndUpInsteadOfClick;
}

bool FineWineInput::click(int x, int y)
{
    return session_ && session_->click(x, y);
}

bool FineWineInput::swipe(int x1, int y1, int x2, int y2, int duration)
{
    return session_ && session_->swipe(x1, y1, x2, y2, duration);
}

bool FineWineInput::touch_down(int contact, int x, int y, int pressure)
{
    return session_ && session_->touch_down(contact, x, y, pressure);
}

bool FineWineInput::touch_move(int contact, int x, int y, int pressure)
{
    return session_ && session_->touch_move(contact, x, y, pressure);
}

bool FineWineInput::touch_up(int contact)
{
    return session_ && session_->touch_up(contact);
}

bool FineWineInput::click_key(int key)
{
    return session_ && session_->click_key(key);
}

bool FineWineInput::input_text(const std::string& text)
{
    return session_ && session_->input_text(text);
}

bool FineWineInput::key_down(int key)
{
    return session_ && session_->key_down(key);
}

bool FineWineInput::key_up(int key)
{
    return session_ && session_->key_up(key);
}

bool FineWineInput::scroll(int dx, int dy)
{
    return session_ && session_->scroll(dx, dy);
}

bool FineWineInput::relative_move(int dx, int dy)
{
    return session_ && session_->relative_move(dx, dy);
}

MAA_CTRL_UNIT_NS_END
