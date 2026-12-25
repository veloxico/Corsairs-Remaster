// Marker of the tracked quest: a diamond over the place to go with the distance
// to it, pinned to the screen edge while the place is out of view, and a caption
// with the quest and the destination. The same entity serves land, sea and the
// world map; quest_tracker.c decides where it points.
//
// Attributes: active, x, y, z, npc (index of a character to follow on land, -1),
// title, hint (what to do, wrapped), place, metres, kilometres (unit names), distance (0 hides the number).
// Script messages: "update" re-reads the attributes, "show" 0/1.

#include "quest_marker.h"

#include "character.h"
#include "core.h"
#include "dx9render.h"
#include "entity.h"
#include "location.h"
#include "model.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

QuestTargetPoint questTargetPoint;

namespace
{
constexpr uint32_t ColorVertexFormat =
    storm_render::vertexFormat::xyzwTransformed | storm_render::vertexFormat::diffuse | storm_render::vertexFormat::tex0;

struct ColorVertex
{
    CVECTOR pos;
    float w;
    uint32_t col;
};

constexpr uint32_t Gold = 0xffffc83c;
constexpr uint32_t Outline = 0xe0000000;
} // namespace

class QuestMarker : public Entity
{
  public:
    ~QuestMarker() override
    {
        questTargetPoint.active = false;
        if (rs && font >= 0)
            rs->UnloadFont(font);
    }

    bool Init() override
    {
        rs = static_cast<VDX9RENDER *>(core.GetService("dx9render"));
        if (!rs)
            return false;
        font = rs->LoadFont("interface_normal");
        return true;
    }

    void ProcessStage(Stage stage, uint32_t) override
    {
        if (stage == Stage::realize)
            Realize();
    }

    uint64_t ProcessMessage(MESSAGE &message) override
    {
        const std::string command = message.String();
        if (command == "show")
            show = message.Long() != 0;
        else if (command == "update")
            ReadAttributes();
        return 0;
    }

  private:
    VDX9RENDER *rs = nullptr;
    int32_t font = -1;
    bool show = true;
    bool active = false;
    bool withDistance = true;
    int32_t npc = -1;
    CVECTOR target{0.f, 0.f, 0.f};
    std::string title, hint, place, metres, kilometres;
    std::vector<std::string> hintLines; // hint broken to wrapWidth
    float wrapWidth = 0.f;
    float captionBottom = 0.f; // the pin stays below the caption

    std::string Text(const char *name) const
    {
        const char *value = AttributesPointer->GetAttribute(name);
        return value ? value : "";
    }

    void ReadAttributes()
    {
        if (!AttributesPointer)
            return;
        active = AttributesPointer->GetAttributeAsDword("active", 0) != 0;
        withDistance = AttributesPointer->GetAttributeAsDword("distance", 1) != 0;
        npc = static_cast<int32_t>(AttributesPointer->GetAttributeAsFloat("npc", -1.f));
        target = CVECTOR(AttributesPointer->GetAttributeAsFloat("x"), AttributesPointer->GetAttributeAsFloat("y"),
                         AttributesPointer->GetAttributeAsFloat("z"));
        title = Text("title");
        place = Text("place");
        if (const auto text = Text("hint"); text != hint)
        {
            hint = text;
            wrapWidth = 0.f;
        }
        metres = Text("metres");
        kilometres = Text("kilometres");
        Publish();
    }

    void Publish() const
    {
        questTargetPoint.active = active;
        questTargetPoint.pos = target;
    }

    static Location *CurrentLocation()
    {
        const auto id = core.GetEntityId("location");
        return id ? static_cast<Location *>(core.GetEntityPointer(id)) : nullptr;
    }

    // People walk about, so their marker is moved every frame.
    void FollowCharacter(Location *location)
    {
        if (npc < 0 || !location)
            return;
        for (const auto &entry : location->supervisor.character)
        {
            auto *character = entry.c;
            if (!character || !character->AttributesPointer ||
                static_cast<int32_t>(character->AttributesPointer->GetAttributeAsFloat("index", -1.f)) != npc)
                continue;
            character->GetPosition(target);
            target.y += 2.1f;
            Publish();
            return;
        }
    }

    void Triangle(const CVECTOR &a, const CVECTOR &b, const CVECTOR &c, uint32_t color) const
    {
        ColorVertex t[3] = {{a, 1.f, color}, {b, 1.f, color}, {c, 1.f, color}};
        rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleList, ColorVertexFormat, 1, t, sizeof(ColorVertex),
                            "battle_only_color");
    }

    void Quad(float l, float t, float r, float b, uint32_t color) const
    {
        ColorVertex q[4] = {{CVECTOR(l, t, 0.f), 1.f, color}, {CVECTOR(r, t, 0.f), 1.f, color},
                            {CVECTOR(l, b, 0.f), 1.f, color}, {CVECTOR(r, b, 0.f), 1.f, color}};
        rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleStrip, ColorVertexFormat, 2, q, sizeof(ColorVertex),
                            "battle_only_color");
    }

    void Diamond(float x, float y, float half, uint32_t color) const
    {
        Triangle(CVECTOR(x - half, y, 0.f), CVECTOR(x, y - half, 0.f), CVECTOR(x + half, y, 0.f), color);
        Triangle(CVECTOR(x - half, y, 0.f), CVECTOR(x + half, y, 0.f), CVECTOR(x, y + half, 0.f), color);
    }

    void Print(const std::string &text, float centre, float top, float scale, uint32_t color) const
    {
        const float width = static_cast<float>(rs->StringWidth(std::string_view(text), font, scale, 0));
        rs->ExtPrint(font, color, 0, PR_ALIGN_LEFT, true, scale, 0, 0, static_cast<int32_t>(centre - width * .5f),
                     static_cast<int32_t>(top), "%s", text.c_str());
    }

    void Realize()
    {
        if (!rs || !show || (title.empty() && !active))
            return;
        auto *location = CurrentLocation();
        FollowCharacter(location);

        storm_render::Matrix view, projection;
        rs->GetTransform(storm_render::TransformView, &view);
        rs->GetTransform(storm_render::TransformProjection, &projection);
        rs->FinalizeSceneEffects();
        storm_render::Viewport vp{};
        rs->GetViewport(&vp);
        const float width = static_cast<float>(vp.Width), height = static_cast<float>(vp.Height);
        if (height < 64.f)
            return;
        const CMatrix identity;
        rs->SetTransform(storm_render::TransformWorld, identity);
        const float scale = std::max(.8f, height / 800.f);
        const float line = font >= 0 ? static_cast<float>(rs->CharHeight(font)) * scale : 0.f;

        DrawCaption(width, height, scale, line);
        if (active)
            DrawMarker(location, view, projection, width, height, scale, line);
    }

    float TextWidth(const std::string &text, float scale) const
    {
        return static_cast<float>(rs->StringWidth(std::string_view(text), font, scale, 0));
    }

    // Break the hint at spaces; done once per text and screen size.
    void WrapHint(float available, float scale)
    {
        if (wrapWidth == available)
            return;
        wrapWidth = available;
        hintLines.clear();
        std::string current;
        for (size_t from = 0; from < hint.size();)
        {
            const auto space = std::min(hint.find(' ', from), hint.size());
            const std::string word = hint.substr(from, space - from);
            from = space + 1;
            if (word.empty())
                continue;
            const std::string longer = current.empty() ? word : current + ' ' + word;
            if (!current.empty() && TextWidth(longer, scale) > available)
            {
                hintLines.push_back(current);
                current = word;
            }
            else
                current = longer;
        }
        if (!current.empty())
            hintLines.push_back(current);
    }

    void DrawCaption(float width, float height, float scale, float line)
    {
        if (font < 0 || title.empty())
            return;
        WrapHint(width * .34f, scale * .9f);
        const float small = scale * .85f, body = scale * .9f;
        float widest = std::max(TextWidth(title, scale), place.empty() ? 0.f : TextWidth(place, small));
        for (const auto &text : hintLines)
            widest = std::max(widest, TextWidth(text, body));
        const float half = widest * .5f + line * .7f;
        // Left of the middle: the message log takes the right half of the top edge.
        const float top = std::round(height * .018f), centre = width * .41f;
        const float hintStep = line * .98f;
        const float placeTop = top + line * 1.2f + hintStep * static_cast<float>(hintLines.size());
        const float bottom = place.empty() ? placeTop + line * .15f : placeTop + line * 1.05f;
        captionBottom = bottom;
        Quad(centre - half, top, centre + half, bottom, 0x90100c08);
        Quad(centre - half, bottom, centre + half, bottom + std::max(1.f, height * .0015f), Gold);
        Print(title, centre, top + line * .15f, scale, Gold);
        for (size_t i = 0; i < hintLines.size(); ++i)
            Print(hintLines[i], centre, top + line * 1.2f + hintStep * static_cast<float>(i), body, 0xffffffff);
        if (!place.empty())
            Print(place, centre, placeTop, small, hintLines.empty() ? 0xffffffff : 0xffd8c8a0);
    }

    void DrawMarker(Location *location, const storm_render::Matrix &view, const storm_render::Matrix &projection,
                    float width, float height, float scale, float line) const
    {
        const auto row = [](const storm_render::Matrix &m, float x, float y, float z, float w, int column) {
            return x * m.m[0][column] + y * m.m[1][column] + z * m.m[2][column] + w * m.m[3][column];
        };
        float eye[4], clip[4];
        for (int i = 0; i < 4; ++i)
            eye[i] = row(view, target.x, target.y, target.z, 1.f, i);
        for (int i = 0; i < 4; ++i)
            clip[i] = row(projection, eye[0], eye[1], eye[2], eye[3], i);

        const float half = std::max(7.f, height * .013f);
        const float marginX = width * .05f, marginTop = std::max(height * .14f, captionBottom + half * 3.f), marginBottom = height * .12f;
        const float cx = width * .5f, cy = height * .5f;
        float x, y;
        bool pinned = false;
        const float w = std::abs(clip[3]) < 1.e-4f ? 1.e-4f : std::abs(clip[3]);
        x = cx + clip[0] / w * cx;
        y = cy - clip[1] / w * cy;
        if (clip[3] <= 0.f)
        {
            // Behind the camera: keep the side, drop to the lower edge.
            pinned = true;
            y = height * 2.f;
        }
        else
            y -= half * 2.f; // the pin stands on the place, not over it
        if (x < marginX || x > width - marginX || y < marginTop || y > height - marginBottom)
            pinned = true;
        float dx = x - cx, dy = y - cy;
        if (pinned)
        {
            // Slide along the ray from the centre to the edge of the free area.
            const float limitX = cx - marginX, limitY = dy < 0.f ? cy - marginTop : cy - marginBottom;
            const float over = std::max(std::abs(dx) / limitX, std::abs(dy) / limitY);
            if (over > 1.f)
                dx /= over, dy /= over;
            x = cx + dx, y = cy + dy;
        }

        Diamond(x, y, half * 1.35f, Outline);
        Diamond(x, y, half, Gold);
        Diamond(x, y, half * .42f, Outline);
        const float length = std::sqrt(dx * dx + dy * dy);
        float ax = 0.f, ay = 1.f; // the tip under the pin
        if (pinned && length > 1.f)
            ax = dx / length, ay = dy / length;
        const float from = half * 1.5f, to = half * 2.4f, side = half * .65f;
        const auto tip = [&](float grow, uint32_t color) {
            Triangle(CVECTOR(x + ax * (to + grow), y + ay * (to + grow), 0.f),
                     CVECTOR(x + ax * (from - grow) - ay * (side + grow), y + ay * (from - grow) + ax * (side + grow), 0.f),
                     CVECTOR(x + ax * (from - grow) + ay * (side + grow), y + ay * (from - grow) - ax * (side + grow), 0.f),
                     color);
        };
        tip(std::max(1.f, half * .14f), Outline);
        tip(0.f, Gold);

        if (!withDistance || font < 0)
            return;
        // From the hero on land, from the camera at sea (the ship is right under it).
        CVECTOR origin, angles;
        float perspective;
        rs->GetCamera(origin, angles, perspective);
        if (location && location->supervisor.player)
            location->supervisor.player->GetPosition(origin);
        const float ox = target.x - origin.x, oz = target.z - origin.z;
        const float distance = std::sqrt(ox * ox + oz * oz);
        char text[64];
        if (distance < 1000.f)
            snprintf(text, sizeof(text), "%d %s", static_cast<int>(distance + .5f), metres.c_str());
        else
            snprintf(text, sizeof(text), "%.1f %s", distance / 1000.f, kilometres.c_str());
        // The number stays on the free side of the pin.
        const float top = (pinned && ay > .35f) || !pinned ? y - half * 1.5f - line * .85f : y + half * 1.5f;
        Print(text, x, top, scale * .85f, 0xffffffff);
    }
};

CREATE_CLASS(QuestMarker)
