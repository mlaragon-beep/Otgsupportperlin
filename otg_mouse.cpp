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
        // Number keys: a mouse grab can swallow the game's own hotbar keys, so bind them here too.
        ctx.bind<"slot1">("Hotbar 1", Key::Num1, [] { (void)act::select_slot(0); });
        ctx.bind<"slot2">("Hotbar 2", Key::Num2, [] { (void)act::select_slot(1); });
        ctx.bind<"slot3">("Hotbar 3", Key::Num3, [] { (void)act::select_slot(2); });
        ctx.bind<"slot4">("Hotbar 4", Key::Num4, [] { (void)act::select_slot(3); });
        ctx.bind<"slot5">("Hotbar 5", Key::Num5, [] { (void)act::select_slot(4); });
        ctx.bind<"slot6">("Hotbar 6", Key::Num6, [] { (void)act::select_slot(5); });
        ctx.bind<"slot7">("Hotbar 7", Key::Num7, [] { (void)act::select_slot(6); });
        ctx.bind<"slot8">("Hotbar 8", Key::Num8, [] { (void)act::select_slot(7); });
        ctx.bind<"slot9">("Hotbar 9", Key::Num9, [] { (void)act::select_slot(8); });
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
        if (grabbed_)
            edgeTurn(s ? *s : abi::ScreenState{});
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
        lastButton_ = e.button;
        lastDown_ = e.down;
        clicks_++;
        if (!grabbed_ || !settings::buttons)
            return Flow::pass;
        bool left = e.button == static_cast<int32_t>(input::Button::Left);
        bool right = e.button == static_cast<int32_t>(input::Button::Right);
        if (!left && !right)
            return Flow::pass;
        if (left)
            attack_ = e.down;
        else
            use_ = e.down;
        // Direct action on press (works even if drive() is ignored), drive() keeps it held.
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

    // Absolute mode cannot lock the cursor: at an edge the position stops changing, so keep turning.
    void edgeTurn(const abi::ScreenState& s) {
        if (!settings::edge_turn || settings::mode != settings::Mode::Absolute || !haveLast_)
            return;
        float w = static_cast<float>(s.guiWidth), h = static_cast<float>(s.guiHeight);
        if (maxX_ > w || maxY_ > h) { // positions are framebuffer pixels
            w = static_cast<float>(s.framebufferWidth);
            h = static_cast<float>(s.framebufferHeight);
        }
        if (w <= 0 || h <= 0)
            return;
        const float mx = w * 0.015f, my = h * 0.015f;
        double dyaw = 0, dpitch = 0;
        if (lastX_ <= mx) dyaw = -1;
        else if (lastX_ >= w - mx - 1) dyaw = 1;
        if (lastY_ <= my) dpitch = -1;
        else if (lastY_ >= h - my - 1) dpitch = 1;
        if (dyaw == 0 && dpitch == 0)
            return;
        auto look = game::look();
        if (!look)
            return;
        const double k = static_cast<double>(settings::edge_speed) * static_cast<double>(settings::sensitivity);
        const double pitch = std::clamp(look->pitch + dpitch * k * (settings::invert_y ? -1.0 : 1.0), -90.0, 90.0);
        (void)act::look(static_cast<float>(look->yaw + dyaw * k), static_cast<float>(pitch));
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
        g.text(4, 40, std::format("otg: grabbed={} raw=({:.1f}, {:.1f}) max=({:.0f}, {:.0f}) moves={}", grabbed_, rawX_, rawY_, maxX_, maxY_, moves_),
               {.color = Rgba::gold});
        g.text(4, 52, std::format("clicks={} lastButton={} down={} atk={} use={}", clicks_, lastButton_, lastDown_, attack_, use_),
               {.color = Rgba::gold});
    }

    bool wanted_ = true, grabbed_ = false, haveLast_ = false, debug_ = false;
    bool attack_ = false, use_ = false;
    float lastX_ = 0, lastY_ = 0, rawX_ = 0, rawY_ = 0, maxX_ = 0, maxY_ = 0;
    int moves_ = 0, clicks_ = 0, lastButton_ = -1;
    bool lastDown_ = false;
};
PERLIN_REGISTER(OtgMouse)
