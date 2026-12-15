#include "UI/RICSettingsWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/NativeWidgetHost.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "TimerManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void URICSettingsWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (UWorld* World = GetWorld())
    {
        // The tab is a separate viewport widget. Open it after the settings panel is attached.
        World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
        {
            if (IsInViewport())
            {
                if (auto* DefaultTab = Cast<UButton>(GetWidgetFromName(TEXT("Button_Gameplay"))))
                {
                    DefaultTab->OnClicked.Broadcast();
                }
            }
        }));
    }
}

void URICGraphicsSettingsWidget::NativeConstruct()
{
    Super::NativeConstruct();
    auto* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
    auto* Body = Cast<UVerticalBox>(GetWidgetFromName(TEXT("VerticalBox_89")));
    if (!Settings || !Body || !WidgetTree || GetWidgetFromName(TEXT("GraphicsControls")))
    {
        return;
    }

    auto* Host = WidgetTree->ConstructWidget<UNativeWidgetHost>(UNativeWidgetHost::StaticClass(),
        TEXT("GraphicsControls"));
    const auto Label = [](const FText& Text)
    {
        return SNew(STextBlock).Text(Text).ColorAndOpacity(FLinearColor::Black)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 22));
    };
    auto Quality = SNew(SSpinBox<int32>)
        .MinValue(-1).MaxValue(4).MinSliderValue(-1).MaxSliderValue(4)
        .Value(FMath::Clamp(Settings->GetOverallScalabilityLevel(), -1, 4));
    auto Fullscreen = SNew(SCheckBox)
        .IsChecked(Settings->GetFullscreenMode() == EWindowMode::Windowed
            ? ECheckBoxState::Unchecked : ECheckBoxState::Checked)
        [Label(NSLOCTEXT("Graphics", "Fullscreen", "Полноэкранный режим"))];
    Host->SetContent(
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 8)
        [Label(NSLOCTEXT("Graphics", "Quality", "Качество графики (−1 — текущее, 0 — низкое, 4 — максимальное)"))]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
        [SNew(SBox).WidthOverride(160)[Quality]]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 16)
        [Fullscreen]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
        [
            SNew(SButton).Text(NSLOCTEXT("Graphics", "Apply", "Применить"))
            .OnClicked(FOnClicked::CreateWeakLambda(Settings, [Settings, Quality, Fullscreen]()
            {
                if (Quality->GetValue() >= 0)
                {
                    Settings->SetOverallScalabilityLevel(Quality->GetValue());
                }
                const bool bWasFullscreen = Settings->GetFullscreenMode() != EWindowMode::Windowed;
                if (Fullscreen->IsChecked() != bWasFullscreen)
                {
                    Settings->SetFullscreenMode(Fullscreen->IsChecked()
                        ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
                }
                Settings->ApplySettings(false);
                Settings->ConfirmVideoMode();
                Settings->SaveSettings();
                return FReply::Handled();
            }))
        ]);
    Body->AddChildToVerticalBox(Host);
}
