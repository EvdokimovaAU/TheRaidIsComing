#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
class USceneComponent;
class USoundBase;

namespace RICSoundEffects
{
    enum class EEffect : uint8
    {
        ArrowShot,
        BallLightning,
        BarrierOff,
        BlowAgainstTree,
        BreakingBarrier,
        Click,
        CombustionWoodenBarrier,
        Construction,
        CreatingBarrier,
        Error,
        GreenZone,
        HitBarrier,
        MageStrike,
        PaymentForConstruction,
        SettingFire,
        StrikeOnTheCapitol,
        Count
    };

    USoundBase* GetSound(EEffect Effect);
    void PlayUI(const UObject* WorldContext, EEffect Effect);
    void PlayAt(const AActor& Actor, EEffect Effect);
    UAudioComponent* StartFireLoop(USceneComponent& Attachment);
}
