#include "UI/RICSettingsWidgets.h"
#include "UI/RICAudioSettingsSubsystem.h"
#include "RICLevelTravel.h"

#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Scalability.h"

void URICSettingsWidget::NativeConstruct()
{
    Super::NativeConstruct();
    // The world timer does not tick while the player is in the pause menu.
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
    {
        if (IsInViewport())
        {
            if (auto* DefaultTab = Cast<UButton>(GetWidgetFromName(TEXT("Button_GraphicSettings"))))
                DefaultTab->OnClicked.Broadcast();
        }
        return false;
    }));
}

void URICSoundSettingsWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (auto* Slider = Cast<USlider>(GetWidgetFromName(TEXT("Slider_Music"))))
        Slider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::PreviewMusicVolume);
}

void URICGraphicsSettingsWidget::NativeOnInitialized()
{
    if (auto* Slider = Cast<USlider>(GetWidgetFromName(TEXT("Slider_651"))))
    {
        Slider->OnValueChanged.RemoveAll(this);
        Slider->SetMinValue(0.f);
        Slider->SetMaxValue(4.f);
    }
    Super::NativeOnInitialized();

    if (auto* Reset = Cast<UButton>(GetWidgetFromName(TEXT("Button_Common"))))
    {
        // The Blueprint resets the display settings before this handler syncs the preset.
        Reset->OnClicked.AddUniqueDynamic(this, &ThisClass::SynchronizeDefaultQuality);
    }
}

void URICGraphicsSettingsWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (auto* Slider = Cast<USlider>(GetWidgetFromName(TEXT("Slider_651"))))
    {
        Slider->OnValueChanged.RemoveAll(this);
        if (auto* Settings = UGameUserSettings::GetGameUserSettings())
        {
            // The Blueprint uses -1 when scalability groups don't form a preset.
            if (Slider->GetValue() < 0.f)
            {
                Settings->ScalabilityQuality = Scalability::GetQualityLevels();
            }
            const int32 Overall = Settings->GetOverallScalabilityLevel();
            Slider->SetValue(Overall >= 0 ? Overall : Settings->GetViewDistanceQuality());
            UpdateQualityLabel(Overall);
        }
        Slider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::SelectQuality);
    }
}

void URICGraphicsSettingsWidget::SelectQuality(float Value)
{
    const int32 Level = FMath::Clamp(FMath::RoundToInt(Value), 0, 4);
    if (auto* Settings = UGameUserSettings::GetGameUserSettings())
    {
        Settings->SetOverallScalabilityLevel(Level);
    }
    UpdateQualityLabel(Level);
}

void URICGraphicsSettingsWidget::SynchronizeDefaultQuality()
{
    auto* Settings = UGameUserSettings::GetGameUserSettings();
    if (!Settings) return;

    const int32 Level = Scalability::GetQualityLevels().ViewDistanceQuality;
    SelectQuality(static_cast<float>(Level));
    if (auto* Slider = Cast<USlider>(GetWidgetFromName(TEXT("Slider_651"))))
    {
        Slider->SetValue(static_cast<float>(Level));
    }
    Settings->ApplySettings(false);
}

void URICGraphicsSettingsWidget::UpdateQualityLabel(int32 Level)
{
    static const FText Names[] = {
        NSLOCTEXT("Graphics", "Low", "Low"),
        NSLOCTEXT("Graphics", "Medium", "Medium"),
        NSLOCTEXT("Graphics", "High", "High"),
        NSLOCTEXT("Graphics", "Epic", "Epic"),
        NSLOCTEXT("Graphics", "Cinematic", "Cinematic")
    };
    if (auto* Label = Cast<UTextBlock>(GetWidgetFromName(TEXT("QualityText"))))
    {
        Label->SetText(Level >= 0 && Level < UE_ARRAY_COUNT(Names)
            ? Names[Level] : NSLOCTEXT("Graphics", "Custom", "Custom"));
    }
}

void URICMainMenuWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (auto* Start = Cast<UButton>(GetWidgetFromName(TEXT("Start"))))
    {
        Start->OnClicked.RemoveAll(this);
        Start->OnClicked.AddUniqueDynamic(this, &ThisClass::StartCampaign);
    }
}

void URICMainMenuWidget::StartCampaign()
{
    if (auto* GameInstance = GetGameInstance())
    {
        if (auto* Progress = GameInstance->GetSubsystem<URICCampaignProgress>())
        {
            RICLevelTravel::OpenLevel(UGameplayStatics::GetPlayerController(this, 0), Progress->GetResumeMap());
        }
    }
}

void URICSoundSettingsWidget::PreviewMusicVolume(float Value)
{
    UWorld* World = GetWorld();
    if (auto* Audio = World ? World->GetSubsystem<URICAudioSettingsSubsystem>() : nullptr)
        Audio->PreviewMusicVolume(Value);
}
