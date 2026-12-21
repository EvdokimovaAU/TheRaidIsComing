#include "UI/RICSwitchHintWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"

void URICSwitchHintWidget::BuildHint()
{
    if (!WidgetTree || WidgetTree->RootWidget) return;
    auto* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
    WidgetTree->RootWidget = Canvas;
    Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void URICSwitchHintWidget::Dismiss()
{
    bDismissing = true;
}

void URICSwitchHintWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
    Super::NativeTick(Geometry, DeltaTime);
    Fade = FMath::Clamp(Fade + (bDismissing ? -1.f : 1.f) * DeltaTime / 0.25f, 0.f, 1.f);
    if (bDismissing && Fade <= 0.f)
    {
        OnFinished.Broadcast();
        RemoveFromParent();
    }
}
