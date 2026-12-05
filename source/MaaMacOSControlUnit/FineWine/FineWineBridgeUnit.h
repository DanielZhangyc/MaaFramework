#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <meojson/json.hpp>

#include "Base/UnitBase.h"
#include "Common/Conf.h"
#include "finewine_bridge.h"

MAA_CTRL_UNIT_NS_BEGIN

class FineWineSession
{
public:
    FineWineSession() = default;
    ~FineWineSession();

    FineWineSession(const FineWineSession&) = delete;
    FineWineSession& operator=(const FineWineSession&) = delete;

    // Attempts to discover and attach to a FineWine window.
    // Sets `matched_finewine = true` if the target window matched an active FineWine window
    // (even if `fw_connect_ex` subsequently failed, so the caller does not fall back to native PostToPid).
    bool try_connect(
        uint32_t window_id,
        MaaMacOSScreencapMethod screencap_method,
        MaaMacOSInputMethod input_method,
        bool& matched_finewine);

    void disconnect() noexcept;
    bool connected() const;

    std::string uuid() const;
    json::object info_json() const;

    std::optional<cv::Mat> screencap();

    bool click(int x, int y);
    bool swipe(int x1, int y1, int x2, int y2, int duration);

    bool touch_down(int contact, int x, int y, int pressure);
    bool touch_move(int contact, int x, int y, int pressure);
    bool touch_up(int contact);

    bool relative_move(int dx, int dy);

    bool click_key(int key);
    bool input_text(const std::string& text);

    bool key_down(int key);
    bool key_up(int key);

    bool scroll(int dx, int dy);

private:
    struct TouchPoint
    {
        int x = 0;
        int y = 0;
    };

    static int contact_to_button(int contact) noexcept;
    static bool is_disconnect_error(int rc) noexcept;
    void handle_status_locked(const char* op, int rc);

    mutable std::mutex mutex_;
    fw_bridge_t* bridge_ = nullptr;
    fw_window_info_t win_info_ { };
    bool connected_ = false;
    std::array<TouchPoint, 5> last_touch_ { };
};

class FineWineScreencap : public ScreencapBase
{
public:
    explicit FineWineScreencap(std::shared_ptr<FineWineSession> session)
        : session_(std::move(session))
    {
    }

    ~FineWineScreencap() override = default;

    std::optional<cv::Mat> screencap() override;

private:
    std::shared_ptr<FineWineSession> session_;
};

class FineWineInput : public InputBase
{
public:
    explicit FineWineInput(std::shared_ptr<FineWineSession> session)
        : session_(std::move(session))
    {
    }

    ~FineWineInput() override = default;

    MaaControllerFeature get_features() const override;

    bool click(int x, int y) override;
    bool swipe(int x1, int y1, int x2, int y2, int duration) override;

    bool touch_down(int contact, int x, int y, int pressure) override;
    bool touch_move(int contact, int x, int y, int pressure) override;
    bool touch_up(int contact) override;

    bool click_key(int key) override;
    bool input_text(const std::string& text) override;

    bool key_down(int key) override;
    bool key_up(int key) override;

    bool scroll(int dx, int dy) override;
    bool relative_move(int dx, int dy) override;

private:
    std::shared_ptr<FineWineSession> session_;
};

MAA_CTRL_UNIT_NS_END
