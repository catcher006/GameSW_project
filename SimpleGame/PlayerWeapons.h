#pragma once

#include <algorithm>
#include <cmath>

struct PlayerWeapons {
    static constexpr float ReloadSeconds=1.65f;
    float ReloadProgress() const {
        return reloading?(std::max)(0.f,1.f-reloadRemaining/ReloadSeconds):0.f;
    }
    static constexpr int MagazineSize = 6;
    int ammo = 0;
    int reserve = 0;
    bool hasGun = false;
    bool reloading = false;
    float reloadRemaining = 0.f;

    bool CanFire() const { return hasGun && !reloading && ammo > 0; }
    bool StartReload() {
        if (!hasGun || reloading || reserve <= 0 || ammo >= MagazineSize) return false;
        reloading = true;
        reloadRemaining = ReloadSeconds;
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
