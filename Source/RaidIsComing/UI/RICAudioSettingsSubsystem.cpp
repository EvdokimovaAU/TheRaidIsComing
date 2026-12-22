#include "UI/RICAudioSettingsSubsystem.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogRICAudioSettings, Log, All);

namespace
{
    float ReadVolume(const USaveGame& Save, FName Name)
    {
        const auto* Property = FindFProperty<FNumericProperty>(Save.GetClass(), Name);
        if (Property && Property->IsFloatingPoint())
        {
            const double Value = Property->GetFloatingPointPropertyValue(
                Property->ContainerPtrToValuePtr<void>(&Save));
            if (FMath::IsFinite(Value))
            {
                return static_cast<float>(FMath::Clamp(Value, 0.0, 1.0));
            }
        }
        return 1.0f;
    }

    constexpr TCHAR MasterClassPath[] =
        TEXT("/Game/UI/MainMenu/MainMenuWidgets/Sound_Classes/SC_Master.SC_Master");
    constexpr TCHAR MusicClassPath[] =
        TEXT("/Game/UI/MainMenu/MainMenuWidgets/Sound_Classes/SC_Music.SC_Music");
    constexpr TCHAR EffectsClassPath[] =
        TEXT("/Game/UI/MainMenu/MainMenuWidgets/Sound_Classes/SC_SFX.SC_SFX");
    constexpr TCHAR MixPath[] =
        TEXT("/Game/UI/MainMenu/MainMenuWidgets/Sound_Classes/SCM_Main.SCM_Main");
}

URICAudioSettingsSubsystem::URICAudioSettingsSubsystem()
{
    static ConstructorHelpers::FObjectFinder<USoundBase> Track(TEXT("/Game/UI/MainMenu/Test2.Test2"));
    BackgroundMusic = Track.Object;
}

bool URICAudioSettingsSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void URICAudioSettingsSubsystem::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    if (World.GetNetMode() == NM_DedicatedServer || !World.GetAudioDevice().IsValid())
    {
        return;
    }

    USoundClass* Music = LoadObject<USoundClass>(nullptr, MusicClassPath);
    if (USoundMix* Mix = LoadObject<USoundMix>(nullptr, MixPath))
        UGameplayStatics::SetBaseSoundMix(&World, Mix);
    if (USaveGame* Save = UGameplayStatics::LoadGameFromSlot(TEXT("SaveSound"), 0))
    {
        USoundMix* Mix = LoadObject<USoundMix>(nullptr, MixPath);
        USoundClass* Master = LoadObject<USoundClass>(nullptr, MasterClassPath);
        USoundClass* Effects = LoadObject<USoundClass>(nullptr, EffectsClassPath);
        if (Mix && Master && Music && Effects)
        {
            const float MasterVolume = ReadVolume(*Save, TEXT("MasterVolume"));
            const float MusicVolume = ReadVolume(*Save, TEXT("MusicVolume"));
            const float EffectsVolume = ReadVolume(*Save, TEXT("SFXVolume"));
            UGameplayStatics::SetSoundMixClassOverride(&World, Mix, Master, MasterVolume, 1.0f, 0.0f, true);
            UGameplayStatics::SetSoundMixClassOverride(&World, Mix, Music, MusicVolume, 1.0f, 0.0f, false);
            UGameplayStatics::SetSoundMixClassOverride(&World, Mix, Effects, EffectsVolume, 1.0f, 0.0f, false);
            UE_LOG(LogRICAudioSettings, Verbose, TEXT("Restored audio on %s: master %.2f, music %.2f, effects %.2f"),
                *World.GetMapName(), MasterVolume, MusicVolume, EffectsVolume);
        }
    }

    if (BackgroundMusic)
    {
        const bool bInMainMenu = UGameplayStatics::GetCurrentLevelName(&World) == TEXT("Main_Menu");
        if (UAudioComponent* Track = UGameplayStatics::CreateSound2D(
            &World, BackgroundMusic, bInMainMenu ? 0.5f : 0.3f))
        {
            Track->SoundClassOverride = Music;
            Track->bIsUISound = true;
            Track->Play();
        }
    }
}

void URICAudioSettingsSubsystem::PreviewMusicVolume(float Value)
{
    if (!FMath::IsFinite(Value)) return;
    USoundClass* Music = LoadObject<USoundClass>(nullptr, MusicClassPath);
    USoundMix* Mix = LoadObject<USoundMix>(nullptr, MixPath);
    if (Music && Mix)
        UGameplayStatics::SetSoundMixClassOverride(this, Mix, Music,
            FMath::Clamp(Value, 0.f, 1.f), 1.f, 0.f, false);
}
