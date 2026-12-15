#include "RICSoundEffects.h"

#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

USoundBase* RICSoundEffects::GetSound(EEffect Effect)
{
    static const TCHAR* const AssetNames[] = {
        TEXT("ArrowShot"), TEXT("BallLightning"), TEXT("BarrierOff"), TEXT("BlowAgainstTree"),
        TEXT("BreakingBarrier"), TEXT("click"), TEXT("CombustionWoodenBarrier"), TEXT("Construction"),
        TEXT("CreatingBarrier"), TEXT("Error"), TEXT("GreenZone"), TEXT("HitBarrier"),
        TEXT("MageStrike"), TEXT("PaymentForConstruction"), TEXT("SettingFire"), TEXT("StrikeOnTheCapitol")
    };
    static_assert(UE_ARRAY_COUNT(AssetNames) == static_cast<int32>(EEffect::Count));
    static TWeakObjectPtr<USoundBase> CachedSounds[UE_ARRAY_COUNT(AssetNames)];

    const int32 Index = static_cast<int32>(Effect);
    if (!CachedSounds[Index].IsValid())
    {
        const TCHAR* Name = AssetNames[Index];
        const FString Path = FString::Printf(TEXT("/Game/UI/Music/%s.%s"), Name, Name);
        CachedSounds[Index] = LoadObject<USoundBase>(nullptr, *Path);
    }
    return CachedSounds[Index].Get();
}

void RICSoundEffects::PlayUI(const UObject* WorldContext, EEffect Effect)
{
    if (USoundBase* Sound = GetSound(Effect))
    {
        UGameplayStatics::PlaySound2D(WorldContext, Sound);
    }
}

void RICSoundEffects::PlayAt(const AActor& Actor, EEffect Effect)
{
    if (!Actor.GetWorld() || Actor.GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    if (USoundBase* Sound = GetSound(Effect))
    {
        UGameplayStatics::PlaySoundAtLocation(&Actor, Sound, Actor.GetActorLocation(), 0.8f);
    }
}

UAudioComponent* RICSoundEffects::StartFireLoop(USceneComponent& Attachment)
{
    const AActor* Owner = Attachment.GetOwner();
    if (!Owner || !Owner->GetWorld() || Owner->GetNetMode() == NM_DedicatedServer)
    {
        return nullptr;
    }

    return UGameplayStatics::SpawnSoundAttached(GetSound(EEffect::CombustionWoodenBarrier), &Attachment,
        NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, true, 0.65f);
}
