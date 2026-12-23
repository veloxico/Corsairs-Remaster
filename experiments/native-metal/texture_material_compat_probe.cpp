#include "texture_material_compat.hpp"
#include "authored_solar.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using storm_metal::compat::decodeToRgba;

struct TxHeader { int32_t flags, width, height, mips, format, mipSize; };
static void require(bool value, const std::string &message) { if (!value) throw std::runtime_error(message); }

static std::vector<uint8_t> decode(const fs::path &path, storm_render::AssetFormat expected) {
    std::ifstream input(path, std::ios::binary); require(bool(input), "missing real asset: " + path.string());
    TxHeader header{}; input.read(reinterpret_cast<char *>(&header), sizeof(header));
    require(header.format == int32_t(expected), "unexpected format: " + path.string());
    std::vector<uint8_t> payload(header.mipSize); input.read(reinterpret_cast<char *>(payload.data()), payload.size());
    require(size_t(input.gcount()) == payload.size(), "truncated mip: " + path.string());
    const unsigned pitch = expected == storm_render::AssetFormat::DXT1 ? std::max(1, (header.width + 3) / 4) * 8 :
                           (expected == storm_render::AssetFormat::DXT3 || expected == storm_render::AssetFormat::DXT5) ? std::max(1, (header.width + 3) / 4) * 16 :
                           expected == storm_render::AssetFormat::A8R8G8B8 ? header.width * 4 : header.width * 2;
    std::vector<uint8_t> rgba;
    require(decodeToRgba(expected, header.width, header.height, payload.data(), payload.size(), pitch, rgba),
            "decode failed: " + path.string());
    require(rgba.size() == size_t(header.width) * header.height * 4, "wrong decoded extent");
    // Single-texel CPU reads must agree with the decoder the GPU upload uses.
    if (storm_metal::compat::texelReadable(expected))
        for (int y = 0; y < header.height; ++y) for (int x = 0; x < header.width; ++x) {
            const uint32_t texel = storm_metal::compat::readTexel(expected, payload.data(), int(pitch), x, y);
            const uint8_t *q = rgba.data() + (size_t(y) * header.width + x) * 4;
            require(texel == (uint32_t(q[3]) << 24 | uint32_t(q[0]) << 16 | uint32_t(q[1]) << 8 | q[2]),
                    "texel read differs from decode: " + path.string());
        }
    return rgba;
}

// The shipped skies are DXT5. Their painted sun drives the outdoor directional
// light, so a format rejection silently removes daylight from the whole game.
static float skySunGain(const fs::path &directory) {
    const char *names[] = {"sky_FR.tga.tx", "sky_LF.tga.tx", "sky_BK.tga.tx", "sky_RT.tga.tx", "sky_UP.tga.tx"};
    struct Face { unsigned width, height; storm_render::AssetFormat format; std::vector<uint8_t> payload; int pitch; } faces[5];
    for (int i = 0; i < 5; ++i) {
        std::ifstream input(directory / names[i], std::ios::binary); require(bool(input), "missing sky: " + directory.string());
        TxHeader header{}; input.read(reinterpret_cast<char *>(&header), sizeof(header));
        auto &f = faces[i]; f.width = header.width; f.height = header.height; f.format = storm_render::AssetFormat(header.format);
        // TX stores uncompressed skies by enum, compressed skies by FourCC.
        require(storm_metal::compat::texelReadable(f.format), "sky format the sun detector cannot read: " + directory.string());
        f.payload.resize(header.mipSize); input.read(reinterpret_cast<char *>(f.payload.data()), f.payload.size());
        f.pitch = f.format == storm_render::AssetFormat::A8R8G8B8 ? f.width * 4
                : (f.width + 3) / 4 * (f.format == storm_render::AssetFormat::DXT1 ? 8 : 16);
    }
    return storm_metal::findAuthoredSolarSource([&](storm_metal::AuthoredSkyCoordinate c) {
        const auto &f = faces[c.face];
        return storm_metal::compat::readTexel(f.format, f.payload.data(), f.pitch,
            std::min(unsigned(std::clamp(c.u, 0.f, 1.f) * f.width), f.width - 1),
            std::min(unsigned(std::clamp(c.v, 0.f, 1.f) * f.height), f.height - 1));
    }).gain;
}

static std::pair<size_t, size_t> alphaRange(const std::vector<uint8_t> &rgba) {
    size_t transparent = 0, partial = 0;
    for (size_t i = 3; i < rgba.size(); i += 4) { transparent += rgba[i] == 0; partial += rgba[i] > 0 && rgba[i] < 255; }
    return {transparent, partial};
}

int main(int argc, char **argv) {
    require(argc == 2, "usage: texture-material-compat-probe RESOURCE/Textures");
    const fs::path root = argv[1];
    struct Asset { const char *name; storm_render::AssetFormat format; bool needsTransparency; };
    const Asset assets[] = {
        {"leafPalms.tga.tx", storm_render::AssetFormat::A1R5G5B5, true},
        {"sailLSCU1.tga.tx", storm_render::AssetFormat::DXT3, true},
        {"back_plants.tga.tx", storm_render::AssetFormat::DXT5, true},
        {"Back_G.tga.tx", storm_render::AssetFormat::DXT1, true},
        {"deckPlanksU1.tga.tx", storm_render::AssetFormat::DXT1, false},
        {"treePalms.tga.tx", storm_render::AssetFormat::A8R8G8B8, true},
        {"Text_sel.tga.tx", storm_render::AssetFormat::A4R4G4B4, true},
    };
    for (const auto &asset : assets) {
        auto rgba = decode(root / asset.name, asset.format); auto [transparent, partial] = alphaRange(rgba);
        if (asset.needsTransparency) require(transparent || partial, std::string("authored alpha lost: ") + asset.name);
        else require(!transparent && !partial, std::string("opaque DXT1 changed alpha class: ") + asset.name);
        std::cout << asset.name << " transparent=" << transparent << " partial=" << partial << '\n';
    }
    for (const char *day : {"07", "10", "13", "16", "19"})
        require(skySunGain(root / "WEATHER/SKIES" / day) > .5f, std::string("daytime sky lost its sun: ") + day);
    for (const char *night : {"01", "24"})
        require(skySunGain(root / "WEATHER/SKIES" / night) == 0.f, std::string("night sky gained a sun: ") + night);
    std::cout << "shipped skies: daytime sun present, night sun absent\n";
    using namespace storm_metal::compat;
    require(alphaCompare(storm_render::CompareGreater, 161, 160) && !alphaCompare(storm_render::CompareGreater, 160, 160), "alpha-test edge");
    Float4 src{.2f,.4f,.6f,.25f},dst{.8f,.6f,.4f,.75f};auto mod=textureOp(storm_render::TextureOpModulate,src,dst,{},{},{},{},{});
    require(mod.a>.187f&&mod.a<.188f,"stage alpha modulation");require(!stageEnabled(storm_render::TextureOpDisable)&&stageEnabled(storm_render::TextureOpModulate),"disabled stage termination contract");
    require(blendFactor(storm_render::BlendSourceAlpha,src,dst).r==.25f&&blendFactor(storm_render::BlendInverseDestinationAlpha,src,dst).r==.25f,"alpha blend factors");
    require(blendFactor(storm_render::BlendSourceColor,src,dst).b==.6f&&blendFactor(storm_render::BlendInverseDestinationColor,src,dst).r>.199f,"color blend factors");
    require(blendFactor(storm_render::BlendSourceAlphaSaturate,src,dst).r==.25f&&blendFactor(storm_render::BlendSourceAlphaSaturate,src,dst).a==1,"source-alpha saturation");
    require(supportsTextureOp(storm_render::TextureOpBlendTextureAlpha)&&!supportsTextureOp(storm_render::TextureOpBumpEnvMap),"explicit supported stage domain");
    std::cout << "PASS: real DXT1/3/5 and A8/A4/A1 assets preserve authored alpha; alpha-test/blend/stage contract\n";
}
