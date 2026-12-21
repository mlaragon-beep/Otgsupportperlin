// OTG Mouse: mouse look, click and scroll for Perlin.
//
//   * input::grab(mouse=true, keyboard=false) makes the host deliver MouseMove / MouseButton /
//     MouseWheel to the plugin. The keyboard is left alone, so WASD keep working natively.
//   * MouseMove only accumulates movement (no host calls). Once per rendered frame the
//     accumulated turn is applied with a single act::look(), which keeps it smooth and cheap.
//   * Clicks act on the targeted block/entity directly and hold attack/use through act::drive().
//   * Number keys 1-9 are polled and select the hotbar slot.
//   * While any screen is open the grab is released so the normal cursor works again.
#include <perlin/perlin.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <mod_settings.hpp>

using namespace perlin;

class OtgMouse : public Plugin {
public:
    void registerCommands(Context& ctx) override {
        ctx.command<"otgmouse">("OTG mouse: toggle | debug", [this](std::optional<std::string> arg) {
            const std::string a = arg.value_or("toggle");
            if (a == "toggle") {
                toggle();
            } else if (a == "debug") {
                debug_ = !debug_;
                (void)act::message("OTG mouse debug {}", debug_ ? "on" : "off");
            } else {
                (void)act::message("usage: /otgmouse [toggle|debug]");
            }
        });
    }

    void onEnable(Context& ctx) override {
        ctx.bind<"toggle">("Toggle OTG mouse", Key::F8, this, &OtgMouse::toggle);
        ctx.hud<"debug">(this, &OtgMouse::drawDebug);
    }

    void onDisable(Context&) override { releaseGrab(); }

    void onTick() {
        if (!settings::enabled || !wanted_) {
            releaseGrab();
            return;
        }
        const auto s = game::screen();
        if (s) {
            fbW_ = static_cast<float>(s->framebufferWidth);
            fbH_ = static_cast<float>(s->framebufferHeight);
        }
        const bool inWorld = s && s->connected && s->screen == abi::Screen::None && !s->paused;
        if (inWorld && !grabbed_)
            takeGrab();
        else if (!inWorld && grabbed_)
            releaseGrab();
        if (!grabbed_)
            return;

        if (attack_ || use_)
            driveHeld(2);
        pollHotbar();

        // Re-read the real look direction when we haven't turned it for a moment
        // (teleports, knockback, other plugins), instead of on every mouse event.
        if (++idleTicks_ >= 3)
            haveLook_ = false;
    }

    void onFrame(const abi::EventFrame& f) {
        if (!grabbed_)
            return;
        double turnYaw = pendYaw_, turnPitch = pendPitch_;
        pendYaw_ = pendPitch_ = 0;
        if (!settings::camera)
            return;

        // Absolute mode cannot lock the cursor: at an edge the position stops changing,
        // so keep turning while the cursor rests there.
        if (settings::edge_turn && settings::mode == settings::Mode::Absolute && haveLast_) {
            float w = static_cast<float>(f.guiWidth), h = static_cast<float>(f.guiHeight);
            if ((maxX_ > w || maxY_ > h) && fbW_ > 0 && fbH_ > 0) {
                w = fbW_;
                h = fbH_;
            }
            if (w > 0 && h > 0) {
                const float mx = w * 0.015f, my = h * 0.015f;
                const double rate = static_cast<double>(settings::edge_speed) * 20.0 *
                                    static_cast<double>(settings::sensitivity) * std::min<double>(f.dt, 0.1);
                if (lastX_ <= mx) turnYaw -= rate;
                else if (lastX_ >= w - mx - 1) turnYaw += rate;
                const double sy = settings::invert_y ? -1.0 : 1.0;
                if (lastY_ <= my) turnPitch -= rate * sy;
                else if (lastY_ >= h - my - 1) turnPitch += rate * sy;
            }
        }
        if (turnYaw == 0 && turnPitch == 0)
            return;
        if (!haveLook_) {
            auto look = game::look();
            if (!look)
                return;
            yaw_ = look->yaw;
            pitch_ = look->pitch;
            haveLook_ = true;
        }
        yaw_ += turnYaw;
        pitch_ = std::clamp(pitch_ + turnPitch, -90.0, 90.0);
        idleTicks_ = 0;
        (void)act::look(static_cast<float>(yaw_), static_cast<float>(pitch_));
    }

    void onMouseMove(const abi::EventMouseMove& e) {
        if (!grabbed_)
            return;
        rawX_ = e.x;
        rawY_ = e.y;
        maxX_ = std::max(maxX_, e.x);
        maxY_ = std::max(maxY_, e.y);
        moves_++;
        double dx = e.x, dy = e.y;
        if (settings::mode == settings::Mode::Absolute) {
            if (!haveLast_) {
                lastX_ = e.x;
                lastY_ = e.y;
                haveLast_ = true;
                return;
            }
            dx = e.x - lastX_;
            dy = e.y - lastY_;
            lastX_ = e.x;
            lastY_ = e.y;
        }
        // 0.15 degrees per unit at sensitivity 1.
        if (!settings::camera)
            return;
        const double k = 0.15 * static_cast<double>(settings::sensitivity);
        pendYaw_ += dx * k;
        pendPitch_ += dy * k * (settings::invert_y ? -1.0 : 1.0);
    }

    Flow onMouseButton(const abi::EventMouseButton& e) {
        lastButton_ = e.button;
        lastDown_ = e.down;
        clicks_++;
        if (!grabbed_ || !settings::buttons)
            return Flow::pass;
        const bool left = e.button == static_cast<int32_t>(input::Button::Left);
        const bool right = e.button == static_cast<int32_t>(input::Button::Right);
        if (!left && !right)
            return Flow::pass;
        if (left)
            attack_ = e.down;
        else
            use_ = e.down;
        if (e.down)
            clickNow(left);
        driveHeld(e.down ? 2 : 1);
        return Flow::pass;
    }

    void onMouseWheel(const abi::EventMouseWheel& e) {
        if (!grabbed_ || !settings::wheel || e.dy == 0)
            return;
        auto inv = game::inventory();
        if (!inv)
            return;
        int dir = e.dy > 0 ? -1 : 1;
        if (settings::reverse_wheel)
            dir = -dir;
        (void)act::select_slot(((inv->selected + dir) % 9 + 9) % 9);
    }

private:
    void toggle() {
        wanted_ = !wanted_;
        if (!wanted_)
            releaseGrab();
        (void)act::toast(wanted_ ? "OTG mouse on" : "OTG mouse off");
    }

    void takeGrab() {
        if (input::grab(true, false).has_value()) {
            grabbed_ = true;
            haveLast_ = false;
            haveLook_ = false;
            pendYaw_ = pendPitch_ = 0;
            for (bool& d : keyDown_)
                d = true; // ignore keys already held when the grab starts
        }
    }

    void releaseGrab() {
        if (grabbed_ || attack_ || use_) {
            attack_ = use_ = false;
            if (grabbed_)
                (void)input::release();
            grabbed_ = false;
        }
    }

    // The grab seems to swallow the game's own number-key handling, so read the keys directly.
    void pollHotbar() {
        static constexpr std::array<game::Control, 9> ctl{
            game::Control::Hotbar1, game::Control::Hotbar2, game::Control::Hotbar3,
            game::Control::Hotbar4, game::Control::Hotbar5, game::Control::Hotbar6,
            game::Control::Hotbar7, game::Control::Hotbar8, game::Control::Hotbar9};
        static constexpr std::array<std::string_view, 9> raw{
            "key.keyboard.1", "key.keyboard.2", "key.keyboard.3", "key.keyboard.4", "key.keyboard.5",
            "key.keyboard.6", "key.keyboard.7", "key.keyboard.8", "key.keyboard.9"};
        for (int i = 0; i < 9; ++i) {
            const bool down = game::input_down(ctl[i]) || game::input_down(raw[i]);
            if (down && !keyDown_[i]) {
                (void)act::select_slot(i);
                lastSlotKey_ = i + 1;
            }
            keyDown_[i] = down;
        }
    }

    void clickNow(bool left) {
        const auto t = game::target();
        if (const auto* b = std::get_if<game::BlockTarget>(&t)) {
            if (left)
                (void)act::break_block(b->pos, b->face);
            else if (!act::use_on(b->pos, b->face))
                (void)act::use_item();
        } else if (const auto* en = std::get_if<game::EntityTarget>(&t)) {
            if (left)
                (void)act::attack(en->entity.runtimeId);
            else
                (void)act::interact(en->entity.runtimeId);
        } else if (left) {
            (void)act::swing();
        } else {
            (void)act::use_item();
        }
    }

    // drive() replaces the input state, so copy the keyboard state into it.
    void driveHeld(int ticks) {
        act::Inputs in;
        in.forward = (game::input_down(game::Control::Forward) ? 1.0f : 0.0f) -
                     (game::input_down(game::Control::Back) ? 1.0f : 0.0f);
        in.strafe = (game::input_down(game::Control::Left) ? 1.0f : 0.0f) -
                    (game::input_down(game::Control::Right) ? 1.0f : 0.0f);
        in.jump = game::input_down(game::Control::Jump);
        in.sneak = game::input_down(game::Control::Sneak);
        in.sprint = game::input_down(game::Control::Sprint);
        in.attack = attack_;
        in.use = use_;
        in.ticks = ticks;
        (void)act::drive(in);
    }

    void drawDebug(ui::Canvas& g) {
        if (!debug_)
            return;
        g.text(4, 40, std::format("otg: grabbed={} raw=({:.1f}, {:.1f}) max=({:.0f}, {:.0f}) moves={}", grabbed_, rawX_,
                                  rawY_, maxX_, maxY_, moves_),
               {.color = Rgba::gold});
        g.text(4, 52, std::format("clicks={} lastButton={} down={} atk={} use={} lastSlotKey={}", clicks_, lastButton_,
                                  lastDown_, attack_, use_, lastSlotKey_),
               {.color = Rgba::gold});
    }

    bool wanted_ = true, grabbed_ = false, haveLast_ = false, debug_ = false;
    bool attack_ = false, use_ = false, haveLook_ = false, lastDown_ = false;
    bool keyDown_[9] = {};
    float lastX_ = 0, lastY_ = 0, rawX_ = 0, rawY_ = 0, maxX_ = 0, maxY_ = 0, fbW_ = 0, fbH_ = 0;
    double yaw_ = 0, pitch_ = 0, pendYaw_ = 0, pendPitch_ = 0;
    int moves_ = 0, clicks_ = 0, lastButton_ = -1, lastSlotKey_ = 0, idleTicks_ = 0;
};
PERLIN_REGISTER(OtgMouse)
