#include "RICBuildMenuWidget.h"
#include "Components/Button.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Layout/ArrangedChildren.h"
#include "InputCoreTypes.h"

void URICBuildMenuWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    if (Button_ArcherTower)
    {
        Button_ArcherTower->OnClicked.AddUniqueDynamic(this, &ThisClass::SelectArcher);
    }
    if (Button_MageTower)
    {
        Button_MageTower->OnClicked.AddUniqueDynamic(this, &ThisClass::SelectMage);
    }
}

void URICBuildMenuWidget::SetAvailableTowers(bool bHasArcherTower, bool bHasMageTower)
{
    bArcherAvailable = bHasArcherTower;
    bMageAvailable = bHasMageTower;
    // Keep both buttons hit-testable so clicks never reach the map.
    if (Button_ArcherTower) Button_ArcherTower->SetRenderOpacity(bArcherAvailable ? 1.f : 0.45f);
    if (Button_MageTower) Button_MageTower->SetRenderOpacity(bMageAvailable ? 1.f : 0.45f);
}

FBox2D URICBuildMenuWidget::GetMenuBounds(const FVector2D& LayoutSize) const
{
    FBox2D Bounds(ForceInit);
    // Пустые отступы Canvas не входят в видимые границы меню.
    if (WidgetTree && Cast<UCanvasPanel>(WidgetTree->RootWidget))
    {
        FArrangedChildren Children(EVisibility::Visible);
        WidgetTree->RootWidget->TakeWidget()->ArrangeChildren(
            FGeometry::MakeRoot(LayoutSize, FSlateLayoutTransform()), Children);
        for (int32 Index = 0; Index < Children.Num(); ++Index)
        {
            const FSlateRect Rect = Children[Index].Geometry.GetLayoutBoundingRect();
            Bounds += FVector2D(Rect.Left, Rect.Top);
            Bounds += FVector2D(Rect.Right, Rect.Bottom);
        }
    }
    return Bounds.bIsValid ? Bounds : FBox2D(FVector2D::ZeroVector, LayoutSize);
}

FReply URICBuildMenuWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Event.GetEffectingButton() == EKeys::RightMouseButton)
    {
        OnCancelled.Broadcast();
        return FReply::Handled();
    }
    return Super::NativeOnMouseButtonDown(Geometry, Event);
}

void URICBuildMenuWidget::SelectArcher()
{
    if (bArcherAvailable) OnTowerSelected.Broadcast(false);
}

void URICBuildMenuWidget::SelectMage()
{
    if (bMageAvailable) OnTowerSelected.Broadcast(true);
}
