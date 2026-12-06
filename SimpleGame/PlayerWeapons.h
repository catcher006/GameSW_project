#pragma once

#include <algorithm>
#include <cmath>

struct PlayerWeapons {
    static constexpr int MagazineSize = 6;
    int ammo = 0;
    int reserve = 0;
    int upgradeLevel = 0;
    bool hasKnife = false;
    bool hasGun = false;
    bool reloading = false;
    float reloadRemaining = 0.f;

    bool CanFire() const { return hasGun && !reloading && ammo > 0; }
    bool StartReload(int combatLevel) {
        if (!hasGun || reloading || reserve <= 0 || ammo >= MagazineSize) return false;
        reloading = true;
        reloadRemaining = std::fmax(0.45f, 1.65f - (combatLevel - 1) * 0.16f);
        return true;
    }
    bool FinishReload(float deltaTime) {
        if (!reloading) return false;
        reloadRemaining -= deltaTime;
        if (!(reloadRemaining <= 0.f)) return false;
        const int loaded = (std::min)(reserve, MagazineSize - ammo);
        ammo += loaded;
        reserve -= loaded;
        reloading = false;
        return true;
    }
};
