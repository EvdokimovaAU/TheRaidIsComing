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

protected:
    virtual void OnUnregister() override;

private:
    TSharedPtr<SWidget> FixedHealthOverlay;
    TOptional<FIntPoint> CachedDisplayedHP;
    FText CachedHealthText;

    UPROPERTY()
    FSlateBrush Frame;
    UPROPERTY()
    FSlateBrush FriendlyFill;
    UPROPERTY()
    FSlateBrush EnemyFill;
};
