#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RICBuildMenuWidget.generated.h"

class UButton;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRICBuildMenuSelection, bool, bMageTower);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRICBuildMenuCancelled);

UCLASS(Abstract, Blueprintable)
class RAIDISCOMING_API URICBuildMenuWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetAvailableTowers(bool bHasArcherTower, bool bHasMageTower);
    FBox2D GetMenuBounds(const FVector2D& LayoutSize) const;
    FRICBuildMenuSelection OnTowerSelected;
    FRICBuildMenuCancelled OnCancelled;

protected:
    virtual void NativeOnInitialized() override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
    bool bArcherAvailable = false;
    bool bMageAvailable = false;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> Button_ArcherTower;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> Button_MageTower;
    UFUNCTION()
    void SelectArcher();
    UFUNCTION()
    void SelectMage();
};
