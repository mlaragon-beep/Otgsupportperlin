// Mouse Clicks: left/right click for Perlin when mouse look already works.
// Does NOT grab the mouse, so the host's own cursor handling is left alone.
//   Left click  : break targeted block / hit targeted player or mob (hold to repeat)
//   Right click : place block / use item / interact with entity (hold to repeat)
//   Wheel       : hotbar slot
// /mouseclicks debug  shows what the plugin receives.
#include <perlin/perlin.hpp>

#include <format>
#include <mod_settings.hpp>

using namespace perlin;

class MouseClicks : public Plugin {
public:
    void registerCommands(Context& ctx) override {
        ctx.command<"mouseclicks">("Mouse Clicks: debug", [this](std::optional<std::string>) {
            debug_ = !debug_;
            (void)act::message("Mouse Clicks debug {}", debug_ ? "on" : "off");
        });
    }

    void onEnable(Context& ctx) override { ctx.hud<"debug">(this, &MouseClicks::drawDebug); }

    void onDisable(Context&) override { left_ = right_ = false; }

    void onTick() {
        if (!settings::enabled || (!left_ && !right_))
            return;
        const auto s = game::screen();
        if (!s || s->screen != abi::Screen::None) { // never keep clicking behind a menu
            left_ = right_ = false;
            return;
        }
        if (settings::hold)
            driveHeld(2);
    }

    Flow onMouseButton(const abi::EventMouseButton& e) {
        clicks_++;
        lastButton_ = e.button;
        lastDown_ = e.down;
        if (!settings::enabled)
            return Flow::pass;
        const bool isLeft = e.button == static_cast<int32_t>(input::Button::Left);
        const bool isRight = e.button == static_cast<int32_t>(input::Button::Right);
        if (!isLeft && !isRight)
            return Flow::pass;
        const auto s = game::screen();
        if (!s || !s->connected || s->screen != abi::Screen::None) {
            left_ = right_ = false;
            return Flow::pass; // let menus handle their own clicks
        }
        if (isLeft)
            left_ = e.down;
        else
            right_ = e.down;
        if (e.down)
            clickNow(isLeft);
        if (settings::hold)
            driveHeld(e.down ? 2 : 1);
        return Flow::pass;
    }

    void onMouseWheel(const abi::EventMouseWheel& e) {
        if (!settings::enabled || !settings::wheel || e.dy == 0)
            return;
        const auto s = game::screen();
        if (!s || s->screen != abi::Screen::None)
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
    void clickNow(bool left) {
        const auto t = game::target();
        if (const auto* b = std::get_if<game::BlockTarget>(&t)) {
            if (left)
                (void)act::break_block(b->pos, b->face);
            else if (!act::use_on(b->pos, b->face))
                (void)act::use_item();
        } else if (const auto* en = std::get_if<game::EntityTarget>(&t)) {
            if (left)
                (void)act::attack(en->entity.runtimeId); // players and mobs
            else
                (void)act::interact(en->entity.runtimeId);
        } else if (left) {
            (void)act::swing();
        } else {
            (void)act::use_item();
        }
    }

    // drive() replaces the input state, so copy the keyboard movement into it.
    void driveHeld(int ticks) {
        act::Inputs in;
        in.forward = (game::input_down(game::Control::Forward) ? 1.0f : 0.0f) -
                     (game::input_down(game::Control::Back) ? 1.0f : 0.0f);
        in.strafe = (game::input_down(game::Control::Left) ? 1.0f : 0.0f) -
                    (game::input_down(game::Control::Right) ? 1.0f : 0.0f);
        in.jump = game::input_down(game::Control::Jump);
        in.sneak = game::input_down(game::Control::Sneak);
        in.sprint = game::input_down(game::Control::Sprint);
        in.attack = left_;
        in.use = right_;
        in.ticks = ticks;
        (void)act::drive(in);
    }

    void drawDebug(ui::Canvas& g) {
        if (!debug_)
            return;
        g.text(4, 40, std::format("clicks={} lastButton={} down={} left={} right={}", clicks_, lastButton_, lastDown_, left_, right_),
               {.color = Rgba::gold});
    }

    bool left_ = false, right_ = false, debug_ = false, lastDown_ = false;
    int clicks_ = 0, lastButton_ = -1;
};
PERLIN_REGISTER(MouseClicks)
