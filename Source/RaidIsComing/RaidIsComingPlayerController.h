// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "GameFramework/PlayerController.h"
#include "Styling/SlateBrush.h"
#include "RaidIsComingPlayerController.generated.h"
class URICBuildMenuWidget;
class ARICPassage;
class ASearchlightZone;
class USearchlightCameraOffset;
class URICMoneyComponent;
class AWaveManager;
class URICStartAttackButton;

class UNiagaraSystem;
class UInputMappingContext;
class UInputAction;
class UPathFollowingComponent;
class ARICBuilding;
class URICConstructionComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

UCLASS(abstract)
class ARaidIsComingPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    void OpenPauseMenu(FText Title = FText::GetEmpty(), bool bCanResume = true);
    ARaidIsComingPlayerController();

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Construction")
    TObjectPtr<URICConstructionComponent> ConstructionComponent;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Money")
    TObjectPtr<URICMoneyComponent> MoneyComponent;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Construction")
    TSubclassOf<ARICBuilding> ArcherTowerClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Construction")
    TSubclassOf<ARICBuilding> MageTowerClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Construction")
    TSubclassOf<ARICBuilding> BarrierClass;

    UPROPERTY(VisibleDefaultsOnly, Category = "AI")
    TObjectPtr<UPathFollowingComponent> PathFollowingComponent;

    UPROPERTY(EditAnywhere, Category = "Input")
    float ShortPressThreshold = 0.2f;

    UPROPERTY(EditAnywhere, Category = "Input")
    TObjectPtr<UNiagaraSystem> FXCursor;

    UPROPERTY(EditAnywhere, Category = "Input")
    TObjectPtr<UInputMappingContext> DefaultMappingContext;

    UPROPERTY(EditAnywhere, Category = "Input")
    TObjectPtr<UInputAction> SetDestinationClickAction;

    UPROPERTY(EditAnywhere, Category = "Input")
    TObjectPtr<UInputAction> SetDestinationTouchAction;

    uint32 bMoveToMouseCursor : 1;
    uint32 bIsTouch : 1;

    FVector CachedDestination;
    float FollowTime = 0.0f;

    bool bSuppressDestinationUntilRelease = false;


    virtual void BeginPlay() override;
    virtual bool InputKey(const FInputKeyEventArgs& Params) override;
    virtual void SetupInputComponent() override;
    void OnConstructionClick();

    void StartArcherTowerPreview();

    void StartTowerPreview(TSubclassOf<ARICBuilding> BuildingClass);
    void CancelBuildingPreview();

    void OnInputStarted();
    void OnMouseInputStarted();
    void OnSetDestinationTriggered();
    void OnSetDestinationReleased();
    void ZoomCameraIn();
    void ZoomCameraOut();
    void OnTouchTriggered();
    void OnTouchReleased();

    void UpdateCachedDestination();
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UPROPERTY(EditDefaultsOnly, Category = "Construction|Menu")
    TSubclassOf<URICBuildMenuWidget> BuildMenuWidgetClass;

private:
    void RecoverLevelThreeCameraPawn();
    TWeakObjectPtr<ASearchlightZone> PreviewLightZone;
    TWeakObjectPtr<USearchlightCameraOffset> LightCameraOffset;
    TSharedPtr<class SWidget> LightBuildMenu;
    UPROPERTY()
    FSlateBrush SearchlightBuildIcon;
    UPROPERTY()
    FSlateBrush BarrierBuildIcon;
    TSharedPtr<class SWidget> BarrierBuildMenu;
    TWeakObjectPtr<ARICPassage> BarrierBuildPassage;
    void OpenBarrierBuildMenu(ARICPassage& Passage);
    void CloseBarrierBuildMenu();
    int32 ActiveLightNumber = 1;
    bool HandleLightClick();
    bool HandleLightKey(const FKey& Key);
    void SelectLight(ASearchlightZone* Zone);
    void OpenLightMenu(ASearchlightZone* Zone);
    void CloseLightMenu();

    bool bIntroTrainingShown = false;
    bool bSwitchTrainingShown = false;
    UPROPERTY(Transient)
    TObjectPtr<class UUserWidget> SwitchTraining;
    UPROPERTY(Transient)
    TObjectPtr<class URICSwitchHintWidget> SwitchHint;
    void ShowSwitchTraining();
    void HideSwitchTraining();
    void PlaySwitchArrowAnimation(const FString& Name);
    bool bSwitchDismissing = false;
    bool bSwitchKeyPlaying = false;
    UFUNCTION()
    void FinishSwitchTraining();
    UPROPERTY(Transient)
    TObjectPtr<class UUserWidget> IntroTraining;
    void HandleTrainingWidgetAdded(class UWidget* Widget, class ULocalPlayer* WidgetPlayer);

    UFUNCTION()
    void FinishIntroTraining(int32 WaveNumber);

    UFUNCTION()
    void ShowSearchlightTraining(bool bNight);

    TSharedPtr<class SWidget> PauseMenu;
    TSharedPtr<class SWidget> PlacementNotice;
    FTimerHandle PlacementNoticeTimer;
    FTimerHandle CombatUIUpdateTimer;
    TOptional<int32> MenuGold;
    void RemovePlacementNotice();
    void UpdateCombatUI();
    void RefreshTowerAvailability();
    void RemovePauseMenu();
    void ResumeFromPause();

    friend class URICStartAttackButton;

    TWeakObjectPtr<AWaveManager> StartAttackWaveManager;
    TWeakObjectPtr<URICStartAttackButton> StartAttackButton;
    void RegisterStartAttackButton(URICStartAttackButton* Button);
    void ClearStartAttackButton();
    void SetGameplayInputMode(bool bAllowUI);

    UFUNCTION()
    void HandleStartAttackClicked();

    UFUNCTION()
    void HandleWaveStarted(int32 WaveNumber);

    UPROPERTY(Transient)
    TObjectPtr<URICBuildMenuWidget> BuildMenuWidget;
    TOptional<FVector> PendingBuildPosition;
    bool bConstructionModeActive = false;
    bool bResolvingBuildMenu = false;
    void OpenBuildMenu();
    void CloseBuildMenu();
    void PositionBuildMenu();
    UFUNCTION()
    void HandleTowerSelected(bool bMageTower);
    UFUNCTION()
    void HandleMenuCancelled();
    UFUNCTION()
    void HandlePlacementRejected(const FText& Reason);
};
