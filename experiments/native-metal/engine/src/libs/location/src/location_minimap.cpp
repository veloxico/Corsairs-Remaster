// Land minimap: a square HUD map in the bottom-left corner.
//
// The static models of the current location are drawn once from above into an
// offscreen texture (the same way BATTLE_NAVIGATOR captures an island). Every
// frame the texture is drawn turned with the camera, with the player arrow and
// the labelled exits that the script publishes in this entity's attributes:
//   markers.<any>.x / .z / .text
// Script messages ("s" + value): "mode" 0 hidden, 1 around the player, 2 the
// whole location; "show" 0/1 (dialogs); "markers" re-read the marker list.

#include "core.h"
#include "dx9render.h"
#include "entity.h"
#include "location.h"
#include "character.h"
#include "model.h"
#include "quest_marker.h"
#include "vma.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t TexVertexFormat =
    storm_render::vertexFormat::xyzwTransformed | storm_render::vertexFormat::tex1 | storm_render::vertexFormat::texCoord2;
constexpr uint32_t ColorVertexFormat =
    storm_render::vertexFormat::xyzwTransformed | storm_render::vertexFormat::diffuse | storm_render::vertexFormat::tex0;

struct TexVertex
{
    CVECTOR pos;
    float w;
    float tu, tv;
};

struct ColorVertex
{
    CVECTOR pos;
    float w;
    uint32_t col;
};

constexpr int32_t MapTextureSize = 1024;
constexpr uint32_t Background = 0xff1c1a16;
constexpr float AroundPlayerSide = 110.f; // metres shown in "around the player" mode

bool EndsWith(const std::string &s, const char *tail)
{
    const std::string t(tail);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// Helpers and walkable data never belong in the picture.
bool IsMapGeometry(const char *name)
{
    if (!name)
        return false;
    std::string s(name);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const auto slash = s.find_last_of("\\/");
    if (slash != std::string::npos)
        s = s.substr(slash + 1);
    // Panoramas around towns (plan1, Churchyard_plan2, plan_KNS) and the
    // backdrops seen through interior windows (inside_back, BigHouseBack).
    for (auto at = s.find("plan"); at != std::string::npos; at = s.find("plan", at + 1))
    {
        const char next = at + 4 < s.size() ? s[at + 4] : '\0';
        if (next == '\0' || next == '_' || std::isdigit(static_cast<unsigned char>(next)))
            return false;
    }
    if (s.find("back") != std::string::npos)
        return false;
    return !(EndsWith(s, "_sb") || EndsWith(s, "_locators") || s.find("patch") != std::string::npos);
}
} // namespace

class LocationMiniMap : public Entity
{
  public:
    ~LocationMiniMap() override
    {
        ReleaseTexture();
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

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        if (stage == Stage::realize)
            Realize(delta);
    }

    uint64_t ProcessMessage(MESSAGE &message) override
    {
        const std::string command = message.String();
        if (command == "mode")
            mode = std::clamp(int32_t(message.Long()), 0, 2);
        else if (command == "show")
            show = message.Long() != 0;
        else if (command == "markers")
            ReadMarkers();
        else if (command == "recapture")
            ReleaseTexture();
        return 0;
    }

  private:
    struct Marker
    {
        float x, z;
        std::string text;
    };

    VDX9RENDER *rs = nullptr;
    int32_t font = -1;
    int32_t mode = 1;
    bool show = true;
    bool captureFailed = false;
    storm_render::Texture *texture = nullptr;
    float mapX = 0.f, mapZ = 0.f, mapSide = 1.f; // world square covered by the texture
    std::vector<Marker> markers;

    void ReleaseTexture()
    {
        if (texture && rs)
            rs->Release(texture);
        texture = nullptr;
        captureFailed = false;
    }

    void ReadMarkers()
    {
        markers.clear();
        auto *list = AttributesPointer ? AttributesPointer->GetAttributeClass("markers") : nullptr;
        if (!list)
            return;
        for (size_t i = 0; i < list->GetAttributesNum(); ++i)
        {
            auto *m = list->GetAttributeClass(uint32_t(i));
            const char *text = m ? m->GetAttribute("text") : nullptr;
            if (!m || !text || !*text)
                continue;
            markers.push_back({m->GetAttributeAsFloat("x"), m->GetAttributeAsFloat("z"), text});
        }
    }

    static Location *CurrentLocation()
    {
        const auto id = core.GetEntityId("location");
        return id ? static_cast<Location *>(core.GetEntityPointer(id)) : nullptr;
    }

    // Draw the location's static models from above into the map texture.
    bool Capture(Location *location)
    {
        auto &ptc = location->GetPtcData();
        float x0 = ptc.min.x, x1 = ptc.max.x, z0 = ptc.min.z, z1 = ptc.max.z;
        float yTop = ptc.max.y + 10.f, yBottom = ptc.min.y - 20.f;
        bool walkable = x1 > x0 && z1 > z0;
        // Model boxes give the roof height, and the extent if there is no patch.
        for (int32_t i = 0; i < location->StaticModelCount(); ++i)
        {
            auto *model = location->StaticModel(i);
            if (!model || !IsMapGeometry(location->StaticModelName(i)))
                continue;
            model->Update();
            int32_t n = 0;
            for (auto *node = model->GetNode(0); node; node = model->GetNode(++n))
            {
                GEOS::INFO gi;
                node->geo->GetInfo(gi);
                const auto c = node->glob_mtx * *(CVECTOR *)&gi.boxcenter;
                yTop = std::max(yTop, c.y + gi.boxsize.y / 2.f + 2.f);
                yBottom = std::min(yBottom, c.y - gi.boxsize.y / 2.f - 2.f);
                if (!walkable)
                {
                    x0 = std::min(x0, c.x - gi.boxsize.x / 2.f), x1 = std::max(x1, c.x + gi.boxsize.x / 2.f);
                    z0 = std::min(z0, c.z - gi.boxsize.z / 2.f), z1 = std::max(z1, c.z + gi.boxsize.z / 2.f);
                }
            }
        }
        if (!(x1 > x0 && z1 > z0) || !std::isfinite(yTop) || !std::isfinite(yBottom))
            return false;
        mapX = (x0 + x1) * .5f;
        mapZ = (z0 + z1) * .5f;
        const float extent = std::max(x1 - x0, z1 - z0);
        mapSide = extent + std::min(24.f, extent * .25f) + 4.f;

        if (rs->CreateTexture(MapTextureSize, MapTextureSize, 1, storm_render::usage::renderTarget,
                              storm_render::AssetFormat::A8R8G8B8, storm_render::MemoryClass::Default,
                              &texture) != storm_render::result::ok || !texture)
            return false;
        storm_render::Surface *target = nullptr, *depth = nullptr;
        if (rs->GetSurfaceLevel(texture, 0, &target) != storm_render::result::ok || !target ||
            rs->CreateDepthStencilSurface(MapTextureSize, MapTextureSize, storm_render::AssetFormat::D24S8,
                                          storm_render::SampleCount::None, &depth) != storm_render::result::ok || !depth)
        {
            if (target)
                target->Release();
            return false;
        }

        storm_render::Matrix oldView, oldProjection, oldWorld;
        rs->GetTransform(storm_render::TransformView, &oldView);
        rs->GetTransform(storm_render::TransformProjection, &oldProjection);
        rs->GetTransform(storm_render::TransformWorld, &oldWorld);
        uint32_t oldFog = 0;
        rs->GetRenderState(storm_render::RenderFog, &oldFog);

        bool done = false;
        if (rs->PushRenderTarget())
        {
            if (rs->SetRenderTarget(target, depth) == storm_render::result::ok)
            {
                const CVECTOR center(mapX, yTop, mapZ);
                CMatrix view;
                view.BuildViewMatrix(center, CVECTOR(mapX, yBottom, mapZ), CVECTOR(0.f, 0.f, 1.f));
                rs->SetTransform(storm_render::TransformView, view);
                storm_render::Matrix projection{};
                const float range = yTop - yBottom;
                projection._11 = projection._22 = 2.f / mapSide;
                projection._33 = 1.f / range;
                projection._44 = 1.f;
                rs->SetTransform(storm_render::TransformProjection, &projection);
                rs->SetRenderState(storm_render::RenderFog, FALSE);
                rs->Clear(storm_render::clear::color | storm_render::clear::depth, Background, 1.f);
                for (int32_t i = 0; i < location->StaticModelCount(); ++i)
                {
                    auto *model = location->StaticModel(i);
                    if (model && IsMapGeometry(location->StaticModelName(i)))
                        model->ProcessStage(Stage::realize, 0);
                }
                // A background frame, so the clamped sampler never smears edge texels
                // across a view that reaches past the captured square.
                const float s = float(MapTextureSize), b = 6.f;
                const auto band = [&](float l, float t, float r, float bt) {
                    ColorVertex q[4] = {{CVECTOR(l, t, 0.f), 1.f, Background}, {CVECTOR(r, t, 0.f), 1.f, Background},
                                        {CVECTOR(l, bt, 0.f), 1.f, Background}, {CVECTOR(r, bt, 0.f), 1.f, Background}};
                    rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleStrip, ColorVertexFormat, 2, q, sizeof(ColorVertex),
                                        "battle_only_color");
                };
                band(0.f, 0.f, s, b), band(0.f, s - b, s, s), band(0.f, 0.f, b, s), band(s - b, 0.f, s, s);
                done = true;
            }
            rs->PopRenderTarget();
        }
        rs->SetRenderState(storm_render::RenderFog, oldFog);
        rs->SetTransform(storm_render::TransformView, &oldView);
        rs->SetTransform(storm_render::TransformProjection, &oldProjection);
        rs->SetTransform(storm_render::TransformWorld, &oldWorld);
        depth->Release();
        target->Release();
        return done;
    }

    void Realize(uint32_t)
    {
        if (!rs || mode == 0 || !show)
            return;
        auto *location = CurrentLocation();
        auto *player = location ? location->supervisor.player : nullptr;
        if (!player || !player->Model())
            return;
        if (!texture && !captureFailed)
        {
            if (!Capture(location))
            {
                ReleaseTexture();
                captureFailed = true;
            }
        }
        if (!texture)
            return;

        rs->FinalizeSceneEffects();
        storm_render::Viewport vp{};
        rs->GetViewport(&vp);
        const float screenH = float(vp.Height), screenW = float(vp.Width);
        if (screenH < 64.f)
            return;
        const float size = std::round(screenH * .26f);
        const float margin = std::round(screenH * .02f);
        const float left = margin, top = screenH - margin - size;
        const float cx = left + size * .5f, cy = top + size * .5f;

        // The map turns with the camera: up on the map is where you look.
        storm_render::Matrix view;
        rs->GetTransform(storm_render::TransformView, &view);
        float fx = view.m[0][2], fz = view.m[2][2];
        const float fl = std::sqrt(fx * fx + fz * fz);
        if (fl < 1.e-4f)
            fx = 0.f, fz = 1.f;
        else
            fx /= fl, fz /= fl;
        const float rx = fz, rz = -fx; // camera right on the ground

        CVECTOR playerPos;
        player->GetPosition(playerPos);
        // Small rooms fill the square instead of floating in a 110 m view.
        const bool around = mode == 1 && mapSide > AroundPlayerSide;
        const float side = around ? AroundPlayerSide : mapSide;
        const float originX = around ? playerPos.x : mapX, originZ = around ? playerPos.z : mapZ;
        const float metresPerPixel = side / size;
        // screen offset (pixels from map centre, y down) -> world
        const auto toWorld = [&](float dx, float dy, float &wx, float &wz) {
            const float right = dx * metresPerPixel, forward = -dy * metresPerPixel;
            wx = originX + rx * right + fx * forward;
            wz = originZ + rz * right + fz * forward;
        };
        // world -> screen offset
        const auto toScreen = [&](float wx, float wz, float &dx, float &dy) {
            const float ox = wx - originX, oz = wz - originZ;
            dx = (ox * rx + oz * rz) / metresPerPixel;
            dy = -(ox * fx + oz * fz) / metresPerPixel;
        };
        const auto uv = [&](float wx, float wz, float &u, float &v) {
            u = .5f + (wx - mapX) / mapSide;
            v = .5f - (wz - mapZ) / mapSide;
        };

        const CMatrix identity;
        rs->SetTransform(storm_render::TransformWorld, identity);

        // frame and background
        const auto quad = [&](float l, float t, float r, float b, uint32_t color) {
            ColorVertex q[4] = {{CVECTOR(l, t, 0.f), 1.f, color}, {CVECTOR(r, t, 0.f), 1.f, color},
                                {CVECTOR(l, b, 0.f), 1.f, color}, {CVECTOR(r, b, 0.f), 1.f, color}};
            rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleStrip, ColorVertexFormat, 2, q, sizeof(ColorVertex),
                                "battle_only_color");
        };
        quad(left - 3.f, top - 3.f, left + size + 3.f, top + size + 3.f, 0xd0b48c4c);
        quad(left - 1.f, top - 1.f, left + size + 1.f, top + size + 1.f, Background);

        // map picture
        TexVertex map[4];
        const float corner[4][2] = {{-.5f, -.5f}, {.5f, -.5f}, {-.5f, .5f}, {.5f, .5f}};
        for (int i = 0; i < 4; ++i)
        {
            float wx, wz;
            toWorld(corner[i][0] * size, corner[i][1] * size, wx, wz);
            map[i].pos = CVECTOR(cx + corner[i][0] * size, cy + corner[i][1] * size, 0.f);
            map[i].w = 1.f;
            uv(wx, wz, map[i].tu, map[i].tv);
        }
        rs->SetTexture(0, texture);
        rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleStrip, TexVertexFormat, 2, map, sizeof(TexVertex),
                            "battle_rectangle");

        // exits and buildings; the ones out of view are pinned to the edge
        const float edge = size * .5f - 8.f;
        const float scale = std::max(.55f, screenH / 1500.f);
        const float lineH = font >= 0 ? float(rs->CharHeight(font)) * scale : 0.f;
        struct Box { float l, t, r, b; };
        std::vector<Box> placed;
        const auto overlaps = [&](const Box &a) {
            for (const auto &p : placed)
                if (a.l < p.r && a.r > p.l && a.t < p.b && a.b > p.t)
                    return true;
            return false;
        };
        for (const auto &m : markers)
        {
            float dx, dy;
            toScreen(m.x, m.z, dx, dy);
            const float far = std::max(std::abs(dx), std::abs(dy));
            const bool pinned = far > edge;
            if (pinned)
                dx *= edge / far, dy *= edge / far;
            const float px = cx + dx, py = cy + dy;
            quad(px - 4.f, py - 4.f, px + 4.f, py + 4.f, 0xff000000);
            quad(px - 3.f, py - 3.f, px + 3.f, py + 3.f, pinned ? 0xffb0a070 : 0xffffd75a);
            if (font < 0)
                continue;
            // Below, above, right, left of the dot; a label with no free place is left out.
            const float w = float(rs->StringWidth(std::string_view(m.text), font, scale, 0));
            const float spots[4][2] = {{px - w * .5f, py + 6.f}, {px - w * .5f, py - 6.f - lineH},
                                       {px + 8.f, py - lineH * .5f}, {px - 8.f - w, py - lineH * .5f}};
            for (const auto &spot : spots)
            {
                Box box{spot[0], spot[1], spot[0] + w, spot[1] + lineH};
                if (box.l < left + 2.f || box.r > left + size - 2.f || box.t < top + 2.f || box.b > top + size - 2.f ||
                    overlaps(box))
                    continue;
                placed.push_back(box);
                rs->ExtPrint(font, pinned ? 0xffd8d0b0 : 0xffffffff, 0, PR_ALIGN_LEFT, true, scale, 0, 0,
                             int32_t(box.l), int32_t(box.t), "%s", m.text.c_str());
                break;
            }
        }

        // the tracked quest's place, on top of every other mark
        if (questTargetPoint.active)
        {
            float dx, dy;
            toScreen(questTargetPoint.pos.x, questTargetPoint.pos.z, dx, dy);
            const float reach = size * .5f - 11.f;
            const float far = std::max(std::abs(dx), std::abs(dy));
            if (far > reach)
                dx *= reach / far, dy *= reach / far;
            const auto diamond = [&](float half, uint32_t color) {
                const float x = cx + dx, y = cy + dy;
                ColorVertex q[4] = {{CVECTOR(x - half, y, 0.f), 1.f, color}, {CVECTOR(x, y - half, 0.f), 1.f, color},
                                    {CVECTOR(x, y + half, 0.f), 1.f, color}, {CVECTOR(x + half, y, 0.f), 1.f, color}};
                rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleStrip, ColorVertexFormat, 2, q, sizeof(ColorVertex),
                                    "battle_only_color");
            };
            const float half = std::max(8.f, size * .032f);
            diamond(half * 1.35f, 0xff000000);
            diamond(half, 0xffffc83c);
            diamond(half * .42f, 0xff000000);
        }

        // player arrow, relative to the camera
        float px = cx, py = cy;
        if (mode == 2)
        {
            float dx, dy;
            toScreen(playerPos.x, playerPos.z, dx, dy);
            px += std::clamp(dx, -edge, edge), py += std::clamp(dy, -edge, edge);
        }
        const auto heading = player->Model()->mtx.Vz();
        float ax = heading.x * rx + heading.z * rz, ay = -(heading.x * fx + heading.z * fz);
        const float al = std::sqrt(ax * ax + ay * ay);
        if (al > 1.e-4f)
            ax /= al, ay /= al;
        else
            ax = 0.f, ay = -1.f;
        const float a = std::max(9.f, size * .045f);
        const auto arrow = [&](float scale, uint32_t color) {
            const float L = a * scale;
            ColorVertex t[3] = {
                {CVECTOR(px + ax * L, py + ay * L, 0.f), 1.f, color},
                {CVECTOR(px - ax * L * .6f - ay * L * .62f, py - ay * L * .6f + ax * L * .62f, 0.f), 1.f, color},
                {CVECTOR(px - ax * L * .6f + ay * L * .62f, py - ay * L * .6f - ax * L * .62f, 0.f), 1.f, color}};
            rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleList, ColorVertexFormat, 1, t, sizeof(ColorVertex),
                                "battle_only_color");
        };
        arrow(1.3f, 0xff000000);
        arrow(1.f, 0xff3cdc5a);
    }
};

CREATE_CLASS(LocationMiniMap)
