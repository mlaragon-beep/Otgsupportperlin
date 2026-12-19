// OTG Mouse: mouse look, click and scroll support for Perlin.
//
// How it works
//   * input::grab(mouse=true, keyboard=false) makes the host deliver MouseMove / MouseButton /
//     MouseWheel to the plugin. The keyboard is left alone, so WASD etc. keep working natively.
//   * MouseMove turns the camera with act::look().
//   * Left / right button hold the attack / use control through act::drive() every tick.
//     drive() overrides inputs, so the current keyboard movement state is mirrored into it.
//   * The wheel selects hotbar slots.
//   * While any screen is open (chat, inventory, pause...) the grab is released so the
//     normal cursor works, and it is taken again when you are back in the world.
//
// Controls: F8 (rebindable) or /otgmouse toggles it. Pressing Escape three times quickly
// always releases every grab (host safety), use F8 to take it back.
#include <perlin/perlin.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <mod_settings.hpp>

using namespace perlin;

class OtgMouse : public Plugin {
public:
    void registerCommands(Context& ctx) override {
        ctx.command<"otgmouse">("OTG mouse: toggle | debug | mode delta|absolute", [this](std::optional<std::string> arg) {
            const std::string a = arg.value_or("toggle");
            if (a == "toggle") {
                toggle();
            } else if (a == "debug") {
                debug_ = !debug_;
                (void)act::message("OTG mouse debug {}", debug_ ? "on" : "off");
            } else if (a == "delta" || a == "absolute") {
                (void)act::message("Set 'Movement reporting' to {} in the OTG Mouse settings page.", a);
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

    // Keep the grab in sync with the current screen and drive held buttons.
    void onTick() {
        if (!settings::enabled || !wanted_) {
            releaseGrab();
            return;
        }
        const auto s = game::screen();
        const bool inWorld = s && s->connected && s->screen == abi::Screen::None && !s->paused;
        if (inWorld && !grabbed_)
            takeGrab();
        else if (!inWorld && grabbed_)
            releaseGrab();

        if (grabbed_ && (attack_ || use_))
            driveHeld(2);
    }

    void onMouseMove(const abi::EventMouseMove& e) {
        if (!grabbed_)
            return;
        rawX_ = e.x;
        rawY_ = e.y;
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
        if (dx == 0 && dy == 0)
            return;
        // Same feel as vanilla at ~50% sensitivity: 0.15 degrees per unit.
        const double k = 0.15 * static_cast<double>(settings::sensitivity);
        auto look = game::look();
        if (!look)
            return;
        double yaw = look->yaw + dx * k;
        double pitch = look->pitch + dy * k * (settings::invert_y ? -1.0 : 1.0);
        pitch = std::clamp(pitch, -90.0, 90.0);
        (void)act::look(static_cast<float>(yaw), static_cast<float>(pitch));
    }

    Flow onMouseButton(const abi::EventMouseButton& e) {
        if (!grabbed_ || !settings::buttons)
            return Flow::pass;
        if (e.button == static_cast<int32_t>(input::Button::Left))
            attack_ = e.down;
        else if (e.button == static_cast<int32_t>(input::Button::Right))
            use_ = e.down;
        else
            return Flow::pass;
        // Apply the edge immediately; onTick keeps it held. On release, send a clean frame.
        driveHeld(e.down ? 2 : 1);
        return Flow::pass;
    }

    void onMouseWheel(const abi::EventMouseWheel& e) {
        if (!grabbed_ || !settings::wheel || e.dy == 0)
            return;
        auto inv = game::inventory();
        if (!inv)
            return;
        int dir = e.dy > 0 ? -1 : 1; // scroll up -> previous slot, like vanilla
        if (settings::reverse_wheel)
            dir = -dir;
        const int slot = ((inv->selected + dir) % 9 + 9) % 9;
        (void)act::select_slot(slot);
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
        g.text(4, 40, std::format("otg: grabbed={} raw=({:.1f}, {:.1f}) atk={} use={}", grabbed_, rawX_, rawY_, attack_, use_),
               {.color = Rgba::gold});
    }

    bool wanted_ = true, grabbed_ = false, haveLast_ = false, debug_ = false;
    bool attack_ = false, use_ = false;
    float lastX_ = 0, lastY_ = 0, rawX_ = 0, rawY_ = 0;
};
PERLIN_REGISTER(OtgMouse)
