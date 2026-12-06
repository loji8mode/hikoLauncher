#pragma once

#include "Models.h"

#include <QString>
#include <QVector>

namespace hiko {

// Exact Minecraft Java Edition player model geometry and 64x64 texture UV specification
// verified against official Mojang PlayerModel.createMesh & ModelPart$Cube.
// Widget-free (lives in hiko_core) so both SkinPreviewWidget and automated tests share one truth.
struct SkinFaceUvSpec {
    // 4 quad corner indices into the box's 8 corners:
    // 0: FTL(-x,+y,+z), 1: FTR(+x,+y,+z), 2: FBR(+x,-y,+z), 3: FBL(-x,-y,+z)
    // 4: BTL(-x,+y,-z), 5: BTR(+x,+y,-z), 6: BBR(+x,-y,-z), 7: BBL(-x,-y,-z)
    int cornerIdx[4] = {0, 1, 2, 3};
    // Texel coordinates on a 64x64 skin texture (may have v0 > v1, e.g. Bottom face per ModelPart$Cube)
    double u0 = 0.0;
    double v0 = 0.0;
    double u1 = 0.0;
    double v1 = 0.0;
    // Outward face normal in model space (+X = player's left / viewer's right, +Y = up, +Z = front)
    double nx = 0.0;
    double ny = 0.0;
    double nz = 1.0;
    // Subtle Minecraft-style directional light factor
    double shade = 1.0;
    const char* faceName = "front";
};

struct SkinBoxPart {
    const char* id = "";
    bool isOverlay = false;
    // Center position in model units (feet at Y = -16, top of head at Y = +16 -> base height = 32)
    double cx = 0.0;
    double cy = 0.0;
    double cz = 0.0;
    // Rendered box dimensions in model units (includes CubeDeformation inflation for overlays)
    double w = 0.0;
    double h = 0.0;
    double d = 0.0;
    // Base integer texture dimensions and UV origin on 64x64 skin sheet
    int uvU = 0;
    int uvV = 0;
    int texW = 0;
    int texH = 0;
    int texD = 0;
};

struct SkinModelGeometry {
    static constexpr double kBaseModelHeight = 32.0; // Head(8) + Torso(12) + Legs(12)
    static constexpr double kHatDeformation = 0.50;  // PlayerModel hat CubeDeformation(0.5F) per side
    static constexpr double kLayerDeformation = 0.25; // Jacket / Sleeves / Pants CubeDeformation(0.25F) per side

    static QVector<SkinBoxPart> buildParts(SkinModel model, bool includeOverlays) {
        const int armW = (model == SkinModel::Slim) ? 3 : 4;
        const double armOffset = 4.0 + armW * 0.5; // Classic: 6.0, Slim: 5.5 (shoulder flush with torso at x = +/-4.0)

        QVector<SkinBoxPart> parts;
        parts.reserve(includeOverlays ? 12 : 6);

        // Base 6 body parts (exact Minecraft Java Edition dimensions, 32 units tall: Y in [-16, +16])
        parts.push_back({"head",      false,  0.0,        12.0, 0.0, 8.0,  8.0,  8.0,  0,  0, 8,    8,  8});
        parts.push_back({"torso",     false,  0.0,         2.0, 0.0, 8.0, 12.0,  4.0, 16, 16, 8,   12,  4});
        parts.push_back({"right_arm", false, -armOffset,   2.0, 0.0, double(armW), 12.0, 4.0, 40, 16, armW, 12, 4});
        parts.push_back({"left_arm",  false, +armOffset,   2.0, 0.0, double(armW), 12.0, 4.0, 32, 48, armW, 12, 4});
        parts.push_back({"right_leg", false, -2.0,       -10.0, 0.0, 4.0, 12.0,  4.0,  0, 16, 4,   12,  4});
        parts.push_back({"left_leg",  false, +2.0,       -10.0, 0.0, 4.0, 12.0,  4.0, 16, 48, 4,   12,  4});

        if (includeOverlays) {
            const double h2 = kHatDeformation * 2.0;   // +1.0 total (0.5 per side)
            const double l2 = kLayerDeformation * 2.0; // +0.5 total (0.25 per side)
            parts.push_back({"hat",          true,  0.0,        12.0, 0.0, 8.0 + h2,        8.0 + h2, 8.0 + h2, 32,  0, 8,    8, 8});
            parts.push_back({"jacket",       true,  0.0,         2.0, 0.0, 8.0 + l2,       12.0 + l2, 4.0 + l2, 16, 32, 8,   12, 4});
            parts.push_back({"right_sleeve", true, -armOffset,   2.0, 0.0, armW + l2,      12.0 + l2, 4.0 + l2, 40, 32, armW, 12, 4});
            parts.push_back({"left_sleeve",  true, +armOffset,   2.0, 0.0, armW + l2,      12.0 + l2, 4.0 + l2, 48, 48, armW, 12, 4});
            parts.push_back({"right_pants",  true, -2.0,       -10.0, 0.0, 4.0 + l2,       12.0 + l2, 4.0 + l2,  0, 32, 4,   12, 4});
            parts.push_back({"left_pants",   true, +2.0,       -10.0, 0.0, 4.0 + l2,       12.0 + l2, 4.0 + l2,  0, 48, 4,   12, 4});
        }
        return parts;
    }

    // Build all 6 faces with exact Minecraft ModelPart$Cube UV mapping:
    // Corner order per face is (TL, TR, BR, BL) corresponding to (u0,v0), (u1,v0), (u1,v1), (u0,v1).
    static QVector<SkinFaceUvSpec> buildFacesForBox(const SkinBoxPart& b) {
        const double u = b.uvU;
        const double v = b.uvV;
        const double w = b.texW;
        const double h = b.texH;
        const double d = b.texD;

        return {
            // Front (+Z): FTL(0), FTR(1), FBR(2), FBL(3)
            {{0, 1, 2, 3}, u + d,             v + d, u + d + w,             v + d + h,  0.0,  0.0,  1.0, 1.00, "front"},
            // Back (-Z): BTR(5), BTL(4), BBL(7), BBR(6)
            {{5, 4, 7, 6}, u + 2 * d + w,     v + d, u + 2 * d + 2 * w,     v + d + h,  0.0,  0.0, -1.0, 0.90, "back"},
            // Player's Right (-X, viewer's left): BTL(4), FTL(0), FBL(3), BBL(7)
            {{4, 0, 3, 7}, u,                 v + d, u + d,                 v + d + h, -1.0,  0.0,  0.0, 0.87, "right"},
            // Player's Left (+X, viewer's right): FTR(1), BTR(5), BBR(6), FBR(2)
            {{1, 5, 6, 2}, u + d + w,         v + d, u + 2 * d + w,         v + d + h,  1.0,  0.0,  0.0, 0.87, "left"},
            // Top (+Y): BTL(4), BTR(5), FTR(1), FTL(0)
            {{4, 5, 1, 0}, u + d,             v,     u + d + w,             v + d,      0.0,  1.0,  0.0, 1.04, "top"},
            // Bottom (-Y): FBL(3), FBR(2), BBR(6), BBL(7)
            // Exact Minecraft ModelPart$Cube UP face has V flipped (v+d at front edge -> v at back edge)!
            {{3, 2, 6, 7}, u + d + w,         v + d, u + d + 2 * w,         v,          0.0, -1.0,  0.0, 0.74, "bottom"}
        };
    }
};

} // namespace hiko
