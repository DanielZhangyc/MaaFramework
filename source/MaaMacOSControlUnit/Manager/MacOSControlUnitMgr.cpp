#include "MacOSControlUnitMgr.h"

#include "MaaFramework/MaaMsg.h"
#include "MaaUtils/Logger.h"

#include "FineWine/FineWineBridgeUnit.h"
#include "Input/GlobalEventInput.h"
#include "Input/PostToPidInput.h"
#include "MacOS/MacOSAppLifecycle.h"
#include "Screencap/ScreenCaptureKitScreencap.h"

MAA_CTRL_UNIT_NS_BEGIN

MacOSControlUnitMgr::MacOSControlUnitMgr(uint32_t window_id, MaaMacOSScreencapMethod screencap_method, MaaMacOSInputMethod input_method)
    : window_id_(window_id)
    , screencap_method_(screencap_method)
    , input_method_(input_method)
{
}

MacOSControlUnitMgr::~MacOSControlUnitMgr()
{
    if (finewine_session_) {
        finewine_session_->disconnect();
    }
}

bool MacOSControlUnitMgr::connect()
{
    connected_ = false;
    screencap_.reset();
    input_.reset();
    if (finewine_session_) {
        finewine_session_->disconnect();
        finewine_session_.reset();
    }

    auto fw_session = std::make_shared<FineWineSession>();
    bool matched_finewine = false;
    if (fw_session->try_connect(window_id_, screencap_method_, input_method_, matched_finewine)) {
        finewine_session_ = std::move(fw_session);
        if (screencap_method_ != MaaMacOSScreencapMethod_None) {
            screencap_ = std::make_shared<FineWineScreencap>(finewine_session_);
        }
        else {
            LogWarn << "No screencap method specified for FineWine session, screencap will not work";
        }
        if (input_method_ != MaaMacOSInputMethod_None) {
            input_ = std::make_shared<FineWineInput>(finewine_session_);
        }
        else {
            LogWarn << "No input method specified for FineWine session, input will not work";
        }
        connected_ = true;
        return true;
    }

    if (matched_finewine) {
        LogError << "Matched FineWine window but failed to attach via libfinewine_bridge";
        return false;
    }

    switch (screencap_method_) {
    case MaaMacOSScreencapMethod_ScreenCaptureKit:
        // 检查macOS版本
        if (__builtin_available(macOS 14.0, *)) {
            screencap_ = std::make_shared<ScreenCaptureKitScreencap>(window_id_);
        }
        else {
            LogError << "macOS 14.0 or later required for ScreenCaptureKit";
            return false;
        }
        break;
    case MaaMacOSScreencapMethod_None:
        LogWarn << "No screencap method specified, screencap will not work";
        break;
    default:
        LogError << "Unknown screencap method: " << static_cast<int>(screencap_method_);
        break;
    }

    switch (input_method_) {
    case MaaMacOSInputMethod_GlobalEvent:
        input_ = std::make_shared<GlobalEventInput>(window_id_);
        break;
    case MaaMacOSInputMethod_PostToPid:
        input_ = std::make_shared<PostToPidInput>(window_id_);
        break;
    case MaaMacOSInputMethod_None:
        LogWarn << "No input method specified, input will not work";
        break;
    default:
        LogError << "Unknown input method: " << static_cast<int>(input_method_);
        break;
    }

    connected_ = true;
    return true;
}

bool MacOSControlUnitMgr::connected() const
{
    if (finewine_session_) {
        return connected_ && finewine_session_->connected();
    }
    return connected_;
}

bool MacOSControlUnitMgr::request_uuid(std::string& uuid)
{
    if (finewine_session_ && finewine_session_->connected()) {
        uuid = finewine_session_->uuid();
        return !uuid.empty();
    }
    uuid = std::to_string(window_id_);
    return true;
}

MaaControllerFeature MacOSControlUnitMgr::get_features() const
{
    MaaControllerFeature feat = MaaControllerFeature_None;
    if (input_) {
        feat |= input_->get_features()
                & (MaaControllerFeature_UseMouseDownAndUpInsteadOfClick | MaaControllerFeature_UseKeyboardDownAndUpInsteadOfClick);
    }
    return feat;
}

bool MacOSControlUnitMgr::start_app(const std::string& intent)
{
    return MacOSAppLifecycle::start_app(intent);
}

bool MacOSControlUnitMgr::stop_app(const std::string& intent)
{
    return MacOSAppLifecycle::stop_app(intent);
}

bool MacOSControlUnitMgr::screencap(cv::Mat& image)
{
    if (!screencap_) {
        LogError << "screencap_ is nullptr";
        return false;
    }

    auto opt = screencap_->screencap();
    if (!opt) {
        LogError << "screencap failed";
        return false;
    }

    image = std::move(*opt);
    return true;
}

bool MacOSControlUnitMgr::click(int x, int y)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->click(x, y);
}

bool MacOSControlUnitMgr::swipe(int x1, int y1, int x2, int y2, int duration)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->swipe(x1, y1, x2, y2, duration);
}

bool MacOSControlUnitMgr::touch_down(int contact, int x, int y, int pressure)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->touch_down(contact, x, y, pressure);
}

bool MacOSControlUnitMgr::touch_move(int contact, int x, int y, int pressure)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->touch_move(contact, x, y, pressure);
}

bool MacOSControlUnitMgr::touch_up(int contact)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->touch_up(contact);
}

bool MacOSControlUnitMgr::relative_move(int dx, int dy)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    if (input_->relative_move(dx, dy)) {
        return true;
    }

    if (!finewine_session_) {
        LogWarn << "relative_move not supported on native macOS controller";
    }
    return false;
}

bool MacOSControlUnitMgr::click_key(int key)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->click_key(key);
}

bool MacOSControlUnitMgr::input_text(const std::string& text)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->input_text(text);
}

bool MacOSControlUnitMgr::key_down(int key)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->key_down(key);
}

bool MacOSControlUnitMgr::key_up(int key)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->key_up(key);
}

bool MacOSControlUnitMgr::scroll(int dx, int dy)
{
    if (!input_) {
        LogError << "input_ is nullptr";
        return false;
    }

    return input_->scroll(dx, dy);
}

bool MacOSControlUnitMgr::inactive()
{
    return true;
}

json::object MacOSControlUnitMgr::get_info() const
{
    json::object info;
    info["type"] = "macos";
    info["window_id"] = window_id_;
    info["screencap_method"] = static_cast<int64_t>(screencap_method_);
    info["input_method"] = static_cast<int64_t>(input_method_);
    if (finewine_session_) {
        for (auto& [k, v] : finewine_session_->info_json()) {
            info[k] = std::move(v);
        }
    }
    return info;
}

MAA_CTRL_UNIT_NS_END
