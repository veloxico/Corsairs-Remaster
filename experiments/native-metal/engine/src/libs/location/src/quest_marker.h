#pragma once

#include "c_vector.h"

// The spot the tracked quest leads to in the current scene, shared by the
// on-screen marker and the land minimap.
struct QuestTargetPoint
{
    bool active = false;
    CVECTOR pos{0.f, 0.f, 0.f};
};
extern QuestTargetPoint questTargetPoint;
