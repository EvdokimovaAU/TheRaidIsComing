#include "UI/RICSettingsWidgets.h"

#include "Components/Button.h"
#include "Engine/World.h"
#include "TimerManager.h"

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
