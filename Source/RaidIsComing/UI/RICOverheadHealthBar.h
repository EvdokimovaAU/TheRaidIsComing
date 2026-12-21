#pragma once

#include "Components/WidgetComponent.h"
#include "RICOverheadHealthBar.generated.h"

UCLASS()
class URICOverheadHealthBar : public UWidgetComponent
{
    GENERATED_BODY()

public:
    URICOverheadHealthBar();

    static void Attach(AActor* Owner, FVector WorldAnchor, FIntPoint Size,
        TAttribute<FVector2D> Health, bool bFriendly, bool bBarrier = false);
    static void UpdateLayout(APlayerController& Controller);

private:
    FVector2D ModifyProjectedLocalPosition(const FGeometry& ViewportGeometry,
        const FVector2D& LocalPosition) override;

    TAttribute<FVector2D> Health;
    double LayoutOffsetY = 0.0;
    TOptional<FIntPoint> CachedDisplayedHP;
    FText CachedHealthText;

    UPROPERTY()
    FSlateBrush Frame;
    UPROPERTY()
    FSlateBrush FriendlyFill;
    UPROPERTY()
    FSlateBrush EnemyFill;
};
