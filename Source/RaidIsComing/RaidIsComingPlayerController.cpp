// Copyright Epic Games, Inc. All Rights Reserved.

#include "RaidIsComingPlayerController.h"
#include "RICSoundEffects.h"
#include "AI/WaveManager.h"
#include "Lighting/DayNightManager.h"
#include "Lighting/Searchlight.h"
#include "Lighting/SearchlightZone.h"
#include "Lighting/SearchlightCameraOffset.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/PlayerStartPIE.h"
#include "RICLevelTravel.h"

#include "Construction/RICBuilding.h"
#include "UI/RICBuildMenuWidget.h"
#include "UI/RICStartAttackButton.h"
#include "UI/RICOverheadHealthBar.h"
#include "UI/RICSwitchHintWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/GameViewportSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Animation/WidgetAnimation.h"
#include "Components/PanelWidget.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/WidgetComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Construction/RICConstructionComponent.h"
#include "Construction/RICMoneyComponent.h"
#include "Construction/RICPassage.h"

#include "Blueprint/AIBlueprintHelperLibrary.h"
#include "Components/InputComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Navigation/PathFollowingComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "RaidIsComing.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
class SPausePanel : public SBorder
{
public:
    FSimpleDelegate Resume;
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
    {
        if (Event.GetKey() == EKeys::Escape)
        {
            if (!Event.IsRepeat())
            {
                Resume.ExecuteIfBound();
            }
            return FReply::Handled();
        }
        return SBorder::OnPreviewKeyDown(Geometry, Event);
    }
};
}

void ARaidIsComingPlayerController::OpenPauseMenu(FText Title, bool bCanResume)
{
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport || PauseMenu.IsValid() || IsPaused() ||
        UGameplayStatics::GetCurrentLevelName(this) == TEXT("Main_Menu") || !SetPause(true))
    {
        return;
    }

    static const FLinearColor Ink = FLinearColor::FromSRGBColor(FColor(24, 19, 13));
    static const FLinearColor Paper = FLinearColor::FromSRGBColor(FColor(194, 155, 109));
    static const FSlateRoundedBoxBrush PanelBrush(Paper, 0.f, Ink, 3.f);
    static const FButtonStyle PauseButtonStyle = FButtonStyle()
        .SetNormal(FSlateRoundedBoxBrush(Paper, 24.f, Ink, 3.f))
        .SetHovered(FSlateRoundedBoxBrush(Paper * FLinearColor(0.85f, 0.85f, 0.85f), 24.f, Ink, 3.f))
        .SetPressed(FSlateRoundedBoxBrush(Paper * FLinearColor(0.73f, 0.73f, 0.73f), 24.f, Ink, 3.f))
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0));
    TSharedRef<SVerticalBox> Items = SNew(SVerticalBox);
    auto AddButton = [this, &Items](FText Label, FOnClicked Action, float Width = 340.f)
    {
        Items->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 9)
        [
            SNew(SBox).WidthOverride(Width).HeightOverride(72.f)
            [
                SNew(SButton).ButtonStyle(&PauseButtonStyle)
                .HAlign(HAlign_Center).VAlign(VAlign_Center)
                .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Action]()
                {
                    RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::Click);
                    return Action.Execute();
                }))
                [
                    SNew(STextBlock).Text(Label).ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 28))
                ]
            ]
        ];
    };
    if (!Title.IsEmpty())
    {
        Items->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 12)
        [
            SNew(STextBlock).Text(Title).ColorAndOpacity(Ink)
            .AutoWrapText(true).Justification(ETextJustify::Center)
        ];
    }
    AddButton(NSLOCTEXT("Pause", "RestartArtwork", "ПЕРЕЗАГРУЗИТЬ"), FOnClicked::CreateWeakLambda(this, [this]()
    {
        RemovePauseMenu();
        RICLevelTravel::RestartCurrentLevel(this);
        return FReply::Handled();
    }));
    AddButton(NSLOCTEXT("Pause", "MenuArtwork", "ВЫЙТИ В МЕНЮ"), FOnClicked::CreateWeakLambda(this, [this]()
    {
        RemovePauseMenu();
        RICLevelTravel::OpenMainMenu(this);
        return FReply::Handled();
    }));
    AddButton(NSLOCTEXT("Pause", "QuitArtwork", "ВЫЙТИ ИЗ ИГРЫ"), FOnClicked::CreateWeakLambda(this, [this]()
    {
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
        return FReply::Handled();
    }));

    if (bCanResume)
    {
        AddButton(NSLOCTEXT("Pause", "ResumeArtwork", "ВЕРНУТЬСЯ В ИГРУ"), FOnClicked::CreateWeakLambda(this, [this]()
        {
            ResumeFromPause();
            return FReply::Handled();
        }), 398.f);
    }

    TSharedRef<SPausePanel> Panel = SNew(SPausePanel)
        .BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
        .BorderBackgroundColor(FLinearColor::Transparent)
        .Visibility(EVisibility::SelfHitTestInvisible)
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(552.f)
            [
                SNew(SBorder).BorderImage(&PanelBrush).Padding(FMargin(42.f, 34.f))
                [Items]
            ]
        ];
    if (bCanResume)
        Panel->Resume.BindUObject(this, &ThisClass::ResumeFromPause);
    PauseMenu = Panel;
    Viewport->AddViewportWidgetContent(Panel, 10000);
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(Panel);
    SetInputMode(Mode);
    bShowMouseCursor = true;
}

void ARaidIsComingPlayerController::RemovePauseMenu()
{
    if (PauseMenu.IsValid())
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            Viewport->RemoveViewportWidgetContent(PauseMenu.ToSharedRef());
        }
        PauseMenu.Reset();
    }
}

void ARaidIsComingPlayerController::ResumeFromPause()
{
    if (SetPause(false))
    {
        RemovePauseMenu();
        SetGameplayInputMode(LightBuildMenu.IsValid() || BarrierBuildMenu.IsValid() ||
            BuildMenuWidget || StartAttackButton.IsValid());
    }
}

ARaidIsComingPlayerController::ARaidIsComingPlayerController()
{
    static ConstructorHelpers::FObjectFinder<UTexture2D> Wall(TEXT("/Game/Assets/UI/Wall.Wall"));
    if (Wall.Succeeded())
    {
        const FIntPoint SourceSize = Wall.Object->GetImportedSize();
        constexpr float IconHeight = 120.f;
        BarrierBuildIcon.SetResourceObject(Wall.Object);
        BarrierBuildIcon.DrawAs = ESlateBrushDrawType::Image;
        BarrierBuildIcon.SetImageSize(FVector2D(
            IconHeight * FMath::Max(1, SourceSize.X) / FMath::Max(1, SourceSize.Y), IconHeight));
    }

    static ConstructorHelpers::FObjectFinder<UTexture2D> Projector(TEXT("/Game/UI/Projector.Projector"));
    if (Projector.Succeeded())
    {
        SearchlightBuildIcon.SetResourceObject(Projector.Object);
        SearchlightBuildIcon.DrawAs = ESlateBrushDrawType::Image;
        constexpr float IconHeight = 120.f;
        const FIntPoint SourceSize = Projector.Object->GetImportedSize();
        SearchlightBuildIcon.SetImageSize(FVector2D(
            IconHeight * FMath::Max(1, SourceSize.X) / FMath::Max(1, SourceSize.Y), IconHeight));
    }

    bIsTouch = false;
    bMoveToMouseCursor = false;

    PathFollowingComponent =
        CreateDefaultSubobject<UPathFollowingComponent>(
            TEXT("Path Following Component"));

    MoneyComponent = CreateDefaultSubobject<URICMoneyComponent>(
        TEXT("MoneyComponent")
    );

    ConstructionComponent =
        CreateDefaultSubobject<URICConstructionComponent>(
            TEXT("ConstructionComponent"));

    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Default;

    CachedDestination = FVector::ZeroVector;
    FollowTime = 0.0f;
}

void ARaidIsComingPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority() && UGameplayStatics::GetCurrentLevelName(this) == TEXT("Level_3"))
    {
        GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
        {
            RecoverLevelThreeCameraPawn();
        }));
    }

    if (IsLocalPlayerController())
    {
        if (!LightCameraOffset.IsValid() && PlayerCameraManager)
            LightCameraOffset = Cast<USearchlightCameraOffset>(
                PlayerCameraManager->AddNewCameraModifier(USearchlightCameraOffset::StaticClass()));
        if (LightCameraOffset.IsValid())
        {
            for (TActorIterator<ARICBuilding> It(GetWorld()); It; ++It)
            {
                if (It->BuildingType == ERICBuildingType::Capitol)
                {
                    LightCameraOffset->SetHomeTarget(It->GetActorLocation());
                    break;
                }
            }
        }

        if (UGameViewportSubsystem* Viewport = UGameViewportSubsystem::Get())
        {
            Viewport->OnWidgetAdded.AddUObject(this, &ThisClass::HandleTrainingWidgetAdded);
        }
        for (TObjectIterator<UUserWidget> Widget; Widget; ++Widget)
        {
            if (Widget->GetWorld() == GetWorld() && Widget->IsInViewport())
            {
                HandleTrainingWidgetAdded(*Widget, Widget->GetOwningLocalPlayer());
            }
        }
        for (TActorIterator<AWaveManager> It(GetWorld()); It; ++It)
        {
            It->OnWaveStarted.AddUniqueDynamic(this, &ThisClass::FinishIntroTraining);
            if (!CombatUIUpdateTimer.IsValid() && GetWorld()->GetGameViewport())
                GetWorldTimerManager().SetTimer(CombatUIUpdateTimer, this, &ThisClass::UpdateCombatUI, 0.05f, true);
        }
        if (UGameplayStatics::GetCurrentLevelName(this) == TEXT("Level_1"))
        {
            for (TActorIterator<ADayNightManager> It(GetWorld()); It; ++It)
                It->OnNightStateChanged.AddUniqueDynamic(this, &ThisClass::ShowSearchlightTraining);
        }
        for (TObjectIterator<UWidgetComponent> Widget; Widget; ++Widget)
        {
            const UClass* WidgetClass = Widget->GetWidgetClass();
            if (Widget->GetWorld() == GetWorld() && WidgetClass &&
                WidgetClass->GetPathName() == TEXT("/Game/UI/WBP_Arrow.WBP_Arrow_C"))
            {
                // Level instances may override the tutorial Blueprint defaults.
                Widget->SetBackgroundColor(FLinearColor::Transparent);
                Widget->SetBlendMode(EWidgetBlendMode::Transparent);
                Widget->SetMaterial(0, nullptr);
            }
        }
    }
    ConstructionComponent->OnPlacementRejected.AddUniqueDynamic(this, &ThisClass::HandlePlacementRejected);
}

void ARaidIsComingPlayerController::RecoverLevelThreeCameraPawn()
{
    AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
    if (GetPawn() || !GameMode)
    {
        return;
    }

    for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
    {
        const APlayerStart& Start = **It;
        if (Start.GetLevel() != GetWorld()->PersistentLevel || Start.IsA<APlayerStartPIE>())
        {
            continue;
        }

        // The Capitol walls now enclose the authored start. Keep a clear fallback
        // behind that start so a rejected spawn cannot leave the view at the origin.
        const FVector Location = Start.GetActorLocation() - Start.GetActorForwardVector() * 380.0
            + FVector(0.0, 0.0, 18.0);
        GameMode->RestartPlayerAtTransform(this, FTransform(Start.GetActorRotation(), Location));
        if (GetPawn())
        {
            return;
        }
    }
}

void ARaidIsComingPlayerController::HandleTrainingWidgetAdded(UWidget* Widget, ULocalPlayer* WidgetPlayer)
{
    auto* Training = Cast<UUserWidget>(Widget);
    if (!Training || Training->GetWorld() != GetWorld() ||
        (WidgetPlayer && WidgetPlayer != GetLocalPlayer()) ||
        Training->GetClass()->GetPathName() != TEXT("/Game/UI/WBP_Training.WBP_Training_C")) return;

    if (UGameplayStatics::GetCurrentLevelName(this) != TEXT("Level_1"))
    {
        if (Training == SwitchTraining) return;
        Training->SetVisibility(ESlateVisibility::Collapsed);
        GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(Training, &UUserWidget::RemoveFromParent));
        return;
    }

    // The shared blueprint contains the switch arrows for Level_2.
    // Keep them hidden in every Level_1 instance, including the night hint.
    for (const FName ArrowName : { FName(TEXT("LeftArrow")), FName(TEXT("RightArrow")) })
    {
        if (UWidget* Arrow = Training->GetWidgetFromName(ArrowName))
            Arrow->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (Training == IntroTraining) return;
    if (!bIntroTrainingShown)
    {
        bIntroTrainingShown = true;
        IntroTraining = Training;
        return;
    }
    Training->SetVisibility(ESlateVisibility::Collapsed);
    GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(Training, &UUserWidget::RemoveFromParent));
}

void ARaidIsComingPlayerController::ShowSwitchTraining()
{
    if (bSwitchTrainingShown || UGameplayStatics::GetCurrentLevelName(this) != TEXT("Level_2")) return;
    bSwitchTrainingShown = true;
    UClass* Class = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/WBP_Training.WBP_Training_C"));
    if (!Class) return;
    SwitchTraining = CreateWidget<UUserWidget>(this, Class);
    if (!SwitchTraining || !SwitchTraining->WidgetTree) return;
    SwitchHint = CreateWidget<URICSwitchHintWidget>(this, URICSwitchHintWidget::StaticClass());
    if (!SwitchHint) return;
    UWidgetTree* Tree = SwitchTraining->WidgetTree;
    UWidget* Left = Tree->FindWidget(TEXT("LeftArrow"));
    UWidget* Right = Tree->FindWidget(TEXT("RightArrow"));
    if (!Left || !Right) return;
    SwitchHint->BuildHint();
    TArray<UWidget*> Widgets;
    Tree->GetAllWidgets(Widgets);
    for (UWidget* Widget : Widgets)
    {
        if (Widget != Left && Widget != Right && !Widget->IsA<UPanelWidget>())
            Widget->SetVisibility(ESlateVisibility::Collapsed);
    }
    UWidget* Original = Tree->RootWidget;
    auto* Overlay = Tree->ConstructWidget<UOverlay>();
    Overlay->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Tree->RootWidget = Overlay;
    if (Original)
    {
        Original->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        if (UOverlaySlot* OriginalSlot = Overlay->AddChildToOverlay(Original))
        {
            OriginalSlot->SetHorizontalAlignment(HAlign_Fill);
            OriginalSlot->SetVerticalAlignment(VAlign_Fill);
        }
    }
    auto* Slot = Overlay->AddChildToOverlay(SwitchHint);
    Slot->SetHorizontalAlignment(HAlign_Fill);
    Slot->SetVerticalAlignment(VAlign_Fill);
    SwitchHint->OnFinished.AddUniqueDynamic(this, &ThisClass::FinishSwitchTraining);
    SwitchTraining->AddToViewport(20);
    SwitchTraining->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    PlaySwitchArrowAnimation(TEXT("OnLeftArrow"));
    PlaySwitchArrowAnimation(TEXT("OnRightArrow"));
}

void ARaidIsComingPlayerController::PlaySwitchArrowAnimation(const FString& Name)
{
    if (!SwitchTraining) return;
    const auto* Class = Cast<UWidgetBlueprintGeneratedClass>(SwitchTraining->GetClass());
    if (!Class) return;
    for (UWidgetAnimation* Animation : Class->Animations)
    {
        if (Animation && Animation->GetFName() == FName(*Name))
        {
            SwitchTraining->PlayAnimation(Animation);
            return;
        }
    }
}

void ARaidIsComingPlayerController::HideSwitchTraining()
{
    if (!SwitchHint || bSwitchDismissing) return;
    bSwitchDismissing = true;
    auto Dismiss = [this]()
    {
        PlaySwitchArrowAnimation(TEXT("OffLeftArrow"));
        PlaySwitchArrowAnimation(TEXT("OffRightArrow"));
        if (SwitchHint) SwitchHint->Dismiss();
    };
    if (bSwitchKeyPlaying)
        GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Dismiss]()
        {
            FTimerHandle Handle;
            GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, Dismiss), 0.18f, false);
        }));
    else Dismiss();
}

void ARaidIsComingPlayerController::FinishSwitchTraining()
{
    if (SwitchTraining) SwitchTraining->RemoveFromParent();
    SwitchTraining = nullptr;
    SwitchHint = nullptr;
    bSwitchDismissing = false;
    bSwitchKeyPlaying = false;
}

void ARaidIsComingPlayerController::FinishIntroTraining(int32)
{
    bIntroTrainingShown = true;
    if (!IsValid(IntroTraining) || UGameplayStatics::GetCurrentLevelName(this) != TEXT("Level_1")) return;
    if (const auto* Lighting = Cast<ADayNightManager>(
        UGameplayStatics::GetActorOfClass(this, ADayNightManager::StaticClass()));
        Lighting && Lighting->IsNight()) return;
    IntroTraining->SetVisibility(ESlateVisibility::Collapsed);
}

void ARaidIsComingPlayerController::ShowSearchlightTraining(bool bNight)
{
    if (!bNight || !IsValid(IntroTraining)) return;
    if (!IntroTraining->IsInViewport()) IntroTraining->AddToViewport();
    IntroTraining->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    const TSet<FName> SearchlightHintNames = {TEXT("Shift"), TEXT("Empty"), TEXT("Indicator")};
    TArray<UWidget*> TrainingWidgets;
    IntroTraining->WidgetTree->GetAllWidgets(TrainingWidgets);
    for (UWidget* Widget : TrainingWidgets)
    {
        if (!SearchlightHintNames.Contains(Widget->GetFName()) && !Widget->IsA<UPanelWidget>())
            Widget->RemoveFromParent();
    }
    if (UFunction* CheckNight = IntroTraining->FindFunction(TEXT("CheckNight"));
        CheckNight && CheckNight->ParmsSize == 0)
    {
        IntroTraining->ProcessEvent(CheckNight, nullptr);
    }
    for (const FName& HintName : SearchlightHintNames)
        if (UWidget* Hint = IntroTraining->GetWidgetFromName(HintName))
            Hint->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void ARaidIsComingPlayerController::OnConstructionClick()
{
    if (!ConstructionComponent || !bConstructionModeActive || bResolvingBuildMenu)
    {
        return;
    }
    if (BuildMenuWidget)
    {
        HandleMenuCancelled();
        return;
    }
    OpenBuildMenu();
}

bool ARaidIsComingPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    // The gameplay controller Blueprint also binds Escape to QuitGame.
    if (Params.Key == EKeys::Escape && IsLocalPlayerController() &&
        UGameplayStatics::GetCurrentLevelName(this) != TEXT("Main_Menu"))
    {
        if (Params.Event == IE_Pressed)
        {
            OpenPauseMenu();
        }
        return true;
    }
    if (Params.Event == IE_Pressed && IsLocalPlayerController() && !IsPaused())
    {
        const bool bArrow = Params.Key == EKeys::Left || Params.Key == EKeys::Right;
        if (bArrow && SwitchHint)
        {
            bSwitchKeyPlaying = true;
            PlaySwitchArrowAnimation(Params.Key == EKeys::Right ? TEXT("ClickRightArrow") : TEXT("ClickLeftArrow"));
            HideSwitchTraining();
        }
        if (HandleLightKey(Params.Key)) return true;
    }
    return Super::InputKey(Params);
}

void ARaidIsComingPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();

    if (!IsLocalPlayerController() || !InputComponent)
    {
        return;
    }

    // Отмена строительства.
    InputComponent->BindKey(
        EKeys::RightMouseButton,
        IE_Pressed,
        this,
        &ARaidIsComingPlayerController::CancelBuildingPreview
    ).bConsumeInput = false;
    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this,
        &ARaidIsComingPlayerController::ZoomCameraIn);
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this,
        &ARaidIsComingPlayerController::ZoomCameraOut);

    // RMB также используется для поворота камеры.
    if (!SetDestinationClickAction || !DefaultMappingContext)
    {
        InputComponent->BindKey(
            EKeys::LeftMouseButton,
            IE_Pressed,
            this,
            &ARaidIsComingPlayerController::OnMouseInputStarted
        ).bConsumeInput = false;
    }

    // Контекст ввода для обычного движения.
    if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
        ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(
            GetLocalPlayer()))
    {
        if (DefaultMappingContext)
        {
            Subsystem->AddMappingContext(DefaultMappingContext, 0);
        }
        else
        {
            UE_LOG(
                LogRaidIsComing,
                Warning,
                TEXT("DefaultMappingContext is not assigned.")
            );
        }
    }

    UEnhancedInputComponent* EnhancedInputComponent =
        Cast<UEnhancedInputComponent>(InputComponent);

    if (!EnhancedInputComponent)
    {
        UE_LOG(
            LogRaidIsComing,
            Error,
            TEXT("'%s': Enhanced Input Component was not found."),
            *GetNameSafe(this)
        );

        return;
    }

    // Управление мышью.
    if (SetDestinationClickAction && DefaultMappingContext)
    {
        EnhancedInputComponent->BindAction(
            SetDestinationClickAction,
            ETriggerEvent::Started,
            this,
            &ARaidIsComingPlayerController::OnMouseInputStarted
        );

        EnhancedInputComponent->BindAction(
            SetDestinationClickAction,
            ETriggerEvent::Triggered,
            this,
            &ARaidIsComingPlayerController::OnSetDestinationTriggered
        );

        EnhancedInputComponent->BindAction(
            SetDestinationClickAction,
            ETriggerEvent::Completed,
            this,
            &ARaidIsComingPlayerController::OnSetDestinationReleased
        );

        EnhancedInputComponent->BindAction(
            SetDestinationClickAction,
            ETriggerEvent::Canceled,
            this,
            &ARaidIsComingPlayerController::OnSetDestinationReleased
        );
    }
    else
    {
        UE_LOG(
            LogRaidIsComing,
            Warning,
            TEXT("Legacy mouse movement disabled: Input Action or Mapping Context missing. Construction uses direct LMB.")
        );
    }

    // Сенсорное управление.
    if (SetDestinationTouchAction)
    {
        EnhancedInputComponent->BindAction(
            SetDestinationTouchAction,
            ETriggerEvent::Started,
            this,
            &ARaidIsComingPlayerController::OnInputStarted
        );

        EnhancedInputComponent->BindAction(
            SetDestinationTouchAction,
            ETriggerEvent::Triggered,
            this,
            &ARaidIsComingPlayerController::OnTouchTriggered
        );

        EnhancedInputComponent->BindAction(
            SetDestinationTouchAction,
            ETriggerEvent::Completed,
            this,
            &ARaidIsComingPlayerController::OnTouchReleased
        );

        EnhancedInputComponent->BindAction(
            SetDestinationTouchAction,
            ETriggerEvent::Canceled,
            this,
            &ARaidIsComingPlayerController::OnTouchReleased
        );
    }
}

void ARaidIsComingPlayerController::OnMouseInputStarted()
{
    if (bResolvingBuildMenu)
    {
        return;
    }
    if (HandleLightClick()) return;
    if (LightBuildMenu.IsValid())
    {
        CloseLightMenu();
        bSuppressDestinationUntilRelease = true;
        return;
    }
    if (ConstructionComponent)
    {
        AActor* Target = ConstructionComponent->GetConstructionTargetUnderCursor(
            ArcherTowerClass, BarrierClass);
        if (Target && !Target->IsA<ARICPassage>())
        {
            CancelBuildingPreview();
            ConstructionComponent->SetPreviewHighlightTarget(Target);
            StartArcherTowerPreview();
            if (bConstructionModeActive)
            {
                OpenBuildMenu();
            }
            if (!BuildMenuWidget)
            {
                CancelBuildingPreview();
            }
            return;
        }

        if (auto* Passage = Cast<ARICPassage>(Target))
        {
            CancelBuildingPreview();
            OpenBarrierBuildMenu(*Passage);
            if (BarrierBuildMenu.IsValid())
            {
                StopMovement();
                RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::GreenZone);
            }
            bSuppressDestinationUntilRelease = true;
            return;
        }

        if (BuildMenuWidget || BarrierBuildMenu.IsValid() || bConstructionModeActive ||
            ConstructionComponent->IsBuildingMode())
        {
            CancelBuildingPreview();
            bSuppressDestinationUntilRelease = true;
            return;
        }
    }

    if (SetDestinationClickAction && DefaultMappingContext)
    {
        OnInputStarted();
    }
    else
    {
        bSuppressDestinationUntilRelease = false;
    }
}

void ARaidIsComingPlayerController::ZoomCameraIn()
{
    if (USpringArmComponent* Boom = GetPawn() ? GetPawn()->FindComponentByClass<USpringArmComponent>() : nullptr)
        Boom->TargetArmLength = FMath::Max(500.f, Boom->TargetArmLength - 100.f);
}

void ARaidIsComingPlayerController::ZoomCameraOut()
{
    if (USpringArmComponent* Boom = GetPawn() ? GetPawn()->FindComponentByClass<USpringArmComponent>() : nullptr)
        Boom->TargetArmLength = FMath::Min(1600.f, Boom->TargetArmLength + 100.f);
}

void ARaidIsComingPlayerController::CancelBuildingPreview()
{
    if (bResolvingBuildMenu)
    {
        return;
    }
    CloseLightMenu();
    CloseBarrierBuildMenu();
    if (BuildMenuWidget)
    {
        CloseBuildMenu();
    }
    bConstructionModeActive = false;
    if (ConstructionComponent)
    {
        ConstructionComponent->CancelPreview();
        ConstructionComponent->SetPreviewHighlightTarget(nullptr);
    }
}

void ARaidIsComingPlayerController::OnInputStarted()
{
    StopMovement();

    FollowTime = 0.0f;

    bSuppressDestinationUntilRelease =
        bConstructionModeActive
        || (ConstructionComponent && ConstructionComponent->IsBuildingMode());

    if (bSuppressDestinationUntilRelease)
    {
        OnConstructionClick();
        return;
    }

    UpdateCachedDestination();
}

void ARaidIsComingPlayerController::OnSetDestinationTriggered()
{
    // Во время превью клик не управляет персонажем.
    if (bConstructionModeActive
        || (ConstructionComponent && ConstructionComponent->IsBuildingMode())
        || bSuppressDestinationUntilRelease)
    {
        return;
    }

    FollowTime += GetWorld()->GetDeltaSeconds();

    UpdateCachedDestination();

    if (APawn* ControlledPawn = GetPawn())
    {
        const FVector WorldDirection =
            (CachedDestination - ControlledPawn->GetActorLocation())
            .GetSafeNormal();

        ControlledPawn->AddMovementInput(
            WorldDirection,
            1.0f,
            false
        );
    }
}

void ARaidIsComingPlayerController::OnSetDestinationReleased()
{
    if (bConstructionModeActive
        || (ConstructionComponent && ConstructionComponent->IsBuildingMode())
        || bSuppressDestinationUntilRelease)
    {
        FollowTime = 0.0f;
        bSuppressDestinationUntilRelease = false;
        return;
    }

    if (FollowTime <= ShortPressThreshold)
    {
        UAIBlueprintHelperLibrary::SimpleMoveToLocation(
            this,
            CachedDestination
        );

        if (FXCursor)
        {
            UNiagaraFunctionLibrary::SpawnSystemAtLocation(
                this,
                FXCursor,
                CachedDestination,
                FRotator::ZeroRotator,
                FVector(1.0f),
                true,
                true,
                ENCPoolMethod::None,
                true
            );
        }
    }

    FollowTime = 0.0f;
}

void ARaidIsComingPlayerController::OnTouchTriggered()
{
    bIsTouch = true;
    OnSetDestinationTriggered();
}

void ARaidIsComingPlayerController::OnTouchReleased()
{
    bIsTouch = false;
    OnSetDestinationReleased();
}

void ARaidIsComingPlayerController::UpdateCachedDestination()
{
    FHitResult Hit;
    bool bHitSuccessful = false;

    if (bIsTouch)
    {
        bHitSuccessful = GetHitResultUnderFinger(
            ETouchIndex::Touch1,
            ECC_Visibility,
            true,
            Hit
        );
    }
    else
    {
        bHitSuccessful = GetHitResultUnderCursor(
            ECC_Visibility,
            true,
            Hit
        );
    }

    if (bHitSuccessful)
    {
        CachedDestination = Hit.Location;
    }
}
void ARaidIsComingPlayerController::StartArcherTowerPreview()
{
    StartTowerPreview(ArcherTowerClass);
}

void ARaidIsComingPlayerController::StartTowerPreview(
    TSubclassOf<ARICBuilding> BuildingClass)
{
    if (!ConstructionComponent)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Cannot select tower: ConstructionComponent is missing."));

        return;
    }

    if (!BuildingClass)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Cannot select tower: assign the tower class in BP_RICPlayerController."));

        return;
    }

    const bool bStarted = ConstructionComponent->StartPreview(BuildingClass);
    if (bStarted)
    {
        bConstructionModeActive = true;
        StopMovement();

        FollowTime = 0.0f;
        bSuppressDestinationUntilRelease = true;
    }
}
void ARaidIsComingPlayerController::OpenBarrierBuildMenu(ARICPassage& Passage)
{
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport || !BarrierBuildIcon.GetResourceObject() || !BarrierClass) return;

    CloseBarrierBuildMenu();
    BarrierBuildPassage = &Passage;
    Passage.SetHighlighted(true);
    const TWeakObjectPtr<ARICPassage> Site = BarrierBuildPassage;
    const int32 Cost = BarrierClass.GetDefaultObject()->GetConstructionCost();
    const FVector2D Size = BarrierBuildIcon.GetImageSize();
    const auto CanAfford = [this, Cost]() { return MoneyComponent && MoneyComponent->CanAfford(Cost); };
    static const FButtonStyle IconStyle = FButtonStyle()
        .SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource())
        .SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));

    BarrierBuildMenu = SNew(SConstraintCanvas)
        .Visibility(EVisibility::SelfHitTestInvisible)
        + SConstraintCanvas::Slot()
        .Alignment(FVector2D::ZeroVector)
        .AutoSize(true)
        .Offset_Lambda([this, Site, Size]()
        {
            FVector2D Point;
            if (!Site.IsValid() || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                this, Site->GetActorLocation(), Point, false))
            {
                return FMargin(-Size.X, -Size.Y, 0.f, 0.f);
            }
            const FVector2D View = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this).GetLocalSize();
            return FMargin(
                FMath::Clamp(Point.X - Size.X * 0.5, 0.0, FMath::Max(0.0, View.X - Size.X)),
                FMath::Clamp(Point.Y - Size.Y, 0.0, FMath::Max(0.0, View.Y - Size.Y)), 0.f, 0.f);
        })
        [
            SNew(SButton)
            .ButtonStyle(&IconStyle)
            .IsFocusable(false)
            .ContentPadding(0.f)
            .OnClicked(FOnClicked::CreateWeakLambda(this, [this, Site, CanAfford]()
            {
                if (CanAfford() && Site.IsValid() && ConstructionComponent->TryPlaceBarrierAtPassage(Site.Get(), BarrierClass))
                {
                    CancelBuildingPreview();
                }
                return FReply::Handled();
            }))
            [
                SNew(SImage).Image(&BarrierBuildIcon)
                .ColorAndOpacity_Lambda([CanAfford]()
                {
                    return FLinearColor(1.f, 1.f, 1.f, CanAfford() ? 1.f : 0.45f);
                })
            ]
        ];
    Viewport->AddViewportWidgetContent(BarrierBuildMenu.ToSharedRef(), 10);
    SetGameplayInputMode(true);
}

void ARaidIsComingPlayerController::CloseBarrierBuildMenu()
{
    if (auto* Passage = BarrierBuildPassage.Get())
        Passage->SetHighlighted(false);
    BarrierBuildPassage.Reset();
    if (!BarrierBuildMenu.IsValid()) return;
    if (auto* Viewport = GetWorld()->GetGameViewport())
        Viewport->RemoveViewportWidgetContent(BarrierBuildMenu.ToSharedRef());
    BarrierBuildMenu.Reset();
    SetGameplayInputMode(LightBuildMenu.IsValid() || BuildMenuWidget || StartAttackButton.IsValid());
}

void ARaidIsComingPlayerController::RegisterStartAttackButton(URICStartAttackButton* Button)
{
    if (!GetLocalPlayer() || !GetWorld())
    {
        Button->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }

    AWaveManager* Manager = nullptr;
    for (TActorIterator<AWaveManager> It(GetWorld()); It; ++It)
    {
        if (!IsValid(*It))
        {
            continue;
        }
        if (Manager)
        {
            UE_LOG(LogTemp, Error,
                TEXT("Multiple WaveManagers found. Keep one manager on the level."));
            Button->SetVisibility(ESlateVisibility::Collapsed);
            return;
        }
        Manager = *It;
    }

    if (!Manager || Manager->LevelPhase != ERICLevelPhase::Preparation ||
        Manager->WaveState == EWaveState::Failed)
    {
        Button->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }

    ClearStartAttackButton();
    StartAttackWaveManager = Manager;
    StartAttackButton = Button;
    Manager->OnWaveStarted.AddUniqueDynamic(this, &ThisClass::HandleWaveStarted);
    Button->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartAttackClicked);
    Button->SetVisibility(ESlateVisibility::Visible);
    SetGameplayInputMode(true);
}

void ARaidIsComingPlayerController::HandleStartAttackClicked()
{
    RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::Click);
    if (AWaveManager* Manager = StartAttackWaveManager.Get())
    {
        Manager->StartNextWave();
    }
}

void ARaidIsComingPlayerController::HandleWaveStarted(int32)
{
    ClearStartAttackButton();
    if (!BuildMenuWidget && !LightBuildMenu.IsValid() && !BarrierBuildMenu.IsValid())
    {
        SetGameplayInputMode(false);
    }
}

void ARaidIsComingPlayerController::ClearStartAttackButton()
{
    if (AWaveManager* Manager = StartAttackWaveManager.Get())
    {
        Manager->OnWaveStarted.RemoveDynamic(this, &ThisClass::HandleWaveStarted);
    }
    StartAttackWaveManager.Reset();

    if (URICStartAttackButton* Button = StartAttackButton.Get())
    {
        Button->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartAttackClicked);
        Button->SetVisibility(ESlateVisibility::Collapsed);
    }
    StartAttackButton.Reset();
}

void ARaidIsComingPlayerController::SetGameplayInputMode(bool bAllowUI)
{
    if (PauseMenu.IsValid())
    {
        return;
    }

    if (bAllowUI)
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
    }
    else
    {
        FInputModeGameOnly Mode;
        Mode.SetConsumeCaptureMouseDown(false);
        SetInputMode(Mode);
    }
    bShowMouseCursor = true;
}

void ARaidIsComingPlayerController::OpenBuildMenu()
{
    if (!BuildMenuWidgetClass)
    {
        HandlePlacementRejected(NSLOCTEXT("Construction", "MissingMenu", "Меню строительства недоступно."));
        return;
    }
    FVector GroundPosition;
    if (!ConstructionComponent->FreezePreview(GroundPosition)) return;
    RemovePlacementNotice();
    PendingBuildPosition = GroundPosition;
    BuildMenuWidget = CreateWidget<URICBuildMenuWidget>(this, BuildMenuWidgetClass);
    if (!BuildMenuWidget)
    {
        PendingBuildPosition.Reset();
        StartArcherTowerPreview();
        return;
    }
    RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::GreenZone);
    BuildMenuWidget->OnTowerSelected.AddUniqueDynamic(this, &ThisClass::HandleTowerSelected);
    BuildMenuWidget->OnCancelled.AddUniqueDynamic(this, &ThisClass::HandleMenuCancelled);
    BuildMenuWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    BuildMenuWidget->AddToViewport(10);
    RefreshTowerAvailability();
    PositionBuildMenu();
    if (!BuildMenuWidget) return;
    SetGameplayInputMode(true);
}

void ARaidIsComingPlayerController::RefreshTowerAvailability()
{
    if (!BuildMenuWidget || !PendingBuildPosition.IsSet()) return;
    const FVector Position = PendingBuildPosition.GetValue();
    BuildMenuWidget->SetAvailableTowers(
        ConstructionComponent->CanPlaceAt(ArcherTowerClass, Position),
        ConstructionComponent->CanPlaceAt(MageTowerClass, Position));
    MenuGold = MoneyComponent ? MoneyComponent->CurrentMoney : 0;
}

void ARaidIsComingPlayerController::UpdateCombatUI()
{
    if (BuildMenuWidget && MenuGold != (MoneyComponent ? MoneyComponent->CurrentMoney : 0))
        RefreshTowerAvailability();
    URICOverheadHealthBar::UpdateLayout(*this);
}

void ARaidIsComingPlayerController::PositionBuildMenu()
{
    if (!BuildMenuWidget || !PendingBuildPosition.IsSet()) return;
    FVector2D Point;
    if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
        this, PendingBuildPosition.GetValue(), Point, true))
    {
        HandleMenuCancelled();
        return;
    }
    BuildMenuWidget->ForceLayoutPrepass();
    const FVector2D Size = BuildMenuWidget->GetDesiredSize();
    const FBox2D Bounds = BuildMenuWidget->GetMenuBounds(Size);
    const FVector2D VisibleSize = Bounds.GetSize();
    int32 Width, Height;
    GetViewportSize(Width, Height);
    const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
    const FVector2D ViewSize(Width / Scale, Height / Scale);
    FVector2D TopLeft = Point - FVector2D(VisibleSize.X * 0.5, VisibleSize.Y + 16.0);
    TopLeft.X = FMath::Clamp(TopLeft.X, 0.0, FMath::Max(0.0, ViewSize.X - VisibleSize.X));
    const double MaxY = FMath::Max(0.0, ViewSize.Y - VisibleSize.Y);
    TopLeft.Y = FMath::Clamp(TopLeft.Y, 0.0, MaxY);
    for (TActorIterator<ARICBuilding> It(GetWorld()); It; ++It)
    {
        if (It->BuildingType != ERICBuildingType::Capitol) continue;
        const auto* HealthBar = It->FindComponentByClass<URICOverheadHealthBar>();
        FVector2D Anchor;
        if (HealthBar && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
            this, HealthBar->GetComponentLocation(), Anchor, true))
        {
            const FVector2D BarSize(HealthBar->GetDrawSize());
            const FVector2D BarTopLeft = Anchor - BarSize * HealthBar->GetPivot();
            const FBox2D BarBounds(BarTopLeft, BarTopLeft + BarSize);
            if (BarBounds.Intersect(FBox2D(TopLeft, TopLeft + VisibleSize)))
            {
                constexpr double Gap = 8.0;
                const double Above = BarBounds.Min.Y - VisibleSize.Y - Gap;
                TopLeft.Y = Above >= 0.0 ? Above : FMath::Min(BarBounds.Max.Y + Gap, MaxY);
            }
        }
        break;
    }
    BuildMenuWidget->SetAlignmentInViewport(FVector2D::ZeroVector);
    BuildMenuWidget->SetDesiredSizeInViewport(Size);
    BuildMenuWidget->SetPositionInViewport(TopLeft - Bounds.Min, false);
}

void ARaidIsComingPlayerController::CloseBuildMenu()
{
    if (BuildMenuWidget)
    {
        BuildMenuWidget->OnTowerSelected.RemoveAll(this);
        BuildMenuWidget->OnCancelled.RemoveAll(this);
        BuildMenuWidget->RemoveFromParent();
        BuildMenuWidget = nullptr;
        SetGameplayInputMode(StartAttackButton.IsValid());
    }
    PendingBuildPosition.Reset();
    MenuGold.Reset();
    bSuppressDestinationUntilRelease = true;
}

void ARaidIsComingPlayerController::HandleTowerSelected(bool bMageTower)
{
    if (!BuildMenuWidget || !PendingBuildPosition.IsSet() || bResolvingBuildMenu
        || !bConstructionModeActive || !ConstructionComponent) return;
    const auto BuildingClass = bMageTower ? MageTowerClass : ArcherTowerClass;
    const FVector Position = PendingBuildPosition.GetValue();
    if (!ConstructionComponent->CanPlaceAt(BuildingClass, Position))
    {
        RefreshTowerAvailability();
        return;
    }
    TGuardValue<bool> ResolvingGuard(bResolvingBuildMenu, true);
    CloseBuildMenu();
    ConstructionComponent->TryPlaceAt(BuildingClass, Position);
    ConstructionComponent->CancelPreview();
    ConstructionComponent->SetPreviewHighlightTarget(nullptr);
    bConstructionModeActive = false;
}

void ARaidIsComingPlayerController::HandleMenuCancelled()
{
    if (BuildMenuWidget)
    {
        CancelBuildingPreview();
    }
}

void ARaidIsComingPlayerController::HandlePlacementRejected(const FText& Reason)
{
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport || !IsLocalPlayerController()) return;

    RemovePlacementNotice();
    PlacementNotice = SNew(SBorder)
        .Visibility(EVisibility::HitTestInvisible)
        .BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
        .HAlign(HAlign_Center).VAlign(VAlign_Bottom)
        .Padding(FMargin(16, 0, 16, 72))
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(FLinearColor(0.035f, 0.025f, 0.018f, 0.96f))
            .Padding(FMargin(16, 8))
            [
                SNew(STextBlock).Text(Reason).WrapTextAt(440.f)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 18)).ColorAndOpacity(FLinearColor::White)
            ]
        ];
    Viewport->AddViewportWidgetContent(PlacementNotice.ToSharedRef(), 20);
    GetWorldTimerManager().SetTimer(PlacementNoticeTimer, this, &ThisClass::RemovePlacementNotice, 4.f);
}

void ARaidIsComingPlayerController::RemovePlacementNotice()
{
    if (!PlacementNotice.IsValid()) return;
    if (auto* Viewport = GetWorld()->GetGameViewport())
        Viewport->RemoveViewportWidgetContent(PlacementNotice.ToSharedRef());
    PlacementNotice.Reset();
}

void ARaidIsComingPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(CombatUIUpdateTimer);
    GetWorldTimerManager().ClearTimer(PlacementNoticeTimer);
    RemovePlacementNotice();
    if (UGameViewportSubsystem* Viewport = UGameViewportSubsystem::Get())
    {
        Viewport->OnWidgetAdded.RemoveAll(this);
    }
    ClearStartAttackButton();
    CloseLightMenu();
    CloseBarrierBuildMenu();
    CloseBuildMenu();
    RemovePauseMenu();
    Super::EndPlay(EndPlayReason);
}

bool ARaidIsComingPlayerController::HandleLightClick()
{
    FHitResult Hit;
    if (!GetHitResultUnderCursor(ECC_Visibility, false, Hit)) return false;
    ASearchlightZone* Zone = Cast<ASearchlightZone>(Hit.GetActor());
    auto* Light = Cast<ASearchlight>(Hit.GetActor());
    const auto* Building = Cast<ARICBuilding>(Hit.GetActor());
    if (!Zone && (Light || (Building && Building->BuildingType == ERICBuildingType::Capitol)))
    {
        for (TActorIterator<ASearchlightZone> It(GetWorld()); It; ++It)
        {
            if ((Light && It->Light == Light) || (!Light && It->Number == 1))
            {
                Zone = *It;
                break;
            }
        }
    }
    if (!Zone) return false;
    CancelBuildingPreview();
    bSuppressDestinationUntilRelease = true;
    if (IsValid(Zone->Light)) SelectLight(Zone);
    else OpenLightMenu(Zone);
    return true;
}

void ARaidIsComingPlayerController::OpenLightMenu(ASearchlightZone* Zone)
{
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport || !IsValid(Zone)) return;
    PreviewLightZone = Zone;
    Zone->SetHighlight(false, true);
    RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::GreenZone);

    const TWeakObjectPtr<ARaidIsComingPlayerController> Controller(this);
    const TWeakObjectPtr<ASearchlightZone> Site(Zone);
    const auto CanBuild = [Controller, Site]()
    {
        return Controller.IsValid() && Site.IsValid() && Controller->MoneyComponent &&
            Site->CanBuild(*Controller->MoneyComponent);
    };
    static const FButtonStyle IconStyle = FButtonStyle()
        .SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource())
        .SetPressed(FSlateNoResource()).SetDisabled(FSlateNoResource())
        .SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
    const TSharedRef<SButton> Button = SNew(SButton)
        .ButtonStyle(&IconStyle)
        .IsFocusable(false)
        .IsEnabled_Lambda(CanBuild)
        .ContentPadding(FMargin(0.f))
        .ToolTipText(FText::Format(NSLOCTEXT("Searchlight", "ProjectorIconHint", "Прожектор №{0} · {1} золота"),
            FText::AsNumber(Zone->Number), FText::AsNumber(ASearchlightZone::ConstructionCost)))
        .OnClicked(FOnClicked::CreateWeakLambda(this, [this, CanBuild]()
        {
            if (!CanBuild()) return FReply::Handled();
            auto* SelectedSite = PreviewLightZone.Get();
            if (IsValid(SelectedSite) && SelectedSite->Build(*MoneyComponent))
            {
                RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::Click);
                SelectLight(SelectedSite);
                ShowSwitchTraining();
            }
            else
            {
                CloseLightMenu();
                HandlePlacementRejected(NSLOCTEXT("Searchlight", "InvalidSite", "Не удалось построить прожектор в этой зоне."));
            }
            return FReply::Handled();
        }))
        [
            SNew(SImage).Image(&SearchlightBuildIcon)
        ];
    Button->SlatePrepass(1.f);
    const FVector2D Size = Button->GetDesiredSize();
    LightBuildMenu = SNew(SConstraintCanvas)
        .Visibility(EVisibility::SelfHitTestInvisible)
        + SConstraintCanvas::Slot()
        .Alignment(FVector2D::ZeroVector)
        .AutoSize(true)
        .Offset_Lambda([Controller, Site, Size]()
        {
            if (!Controller.IsValid() || !Site.IsValid()) return FMargin(0.f);
            int32 Width = 0, Height = 0;
            Controller->GetViewportSize(Width, Height);
            const FVector2D Pixels(Width, Height);
            if (Pixels.X <= 0.0 || Pixels.Y <= 0.0) return FMargin(0.f);
            FVector2D View = UWidgetLayoutLibrary::GetViewportWidgetGeometry(Controller.Get()).GetLocalSize();
            if (View.IsNearlyZero()) View = Pixels;
            FVector2D Point;
            if (Controller->ProjectWorldLocationToScreen(Site->GetActorLocation(), Point))
                Point = Point / Pixels * View;
            else
                Point = View * FVector2D(0.5, 0.9);
            return FMargin(
                FMath::Clamp(Point.X - Size.X * 0.5, 0.0, FMath::Max(0.0, View.X - Size.X)),
                FMath::Clamp(Point.Y - Size.Y - 16.0, 0.0, FMath::Max(0.0, View.Y - Size.Y)), 0.f, 0.f);
        })
        [
            SNew(SBorder)
            .Padding(0.f)
            .BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
            .ColorAndOpacity_Lambda([CanBuild]()
            {
                return FLinearColor(1.f, 1.f, 1.f, CanBuild() ? 1.f : 0.5f);
            })
            .OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent& Event)
            {
                return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
            })
            [Button]
        ];
    Viewport->AddViewportWidgetContent(LightBuildMenu.ToSharedRef(), 10);
    SetGameplayInputMode(true);
}

void ARaidIsComingPlayerController::CloseLightMenu()
{
    if (!LightBuildMenu.IsValid()) return;
    if (auto* Site = PreviewLightZone.Get()) Site->SetHighlight(false, false);
    PreviewLightZone.Reset();
    if (auto* Viewport = GetWorld()->GetGameViewport())
        Viewport->RemoveViewportWidgetContent(LightBuildMenu.ToSharedRef());
    LightBuildMenu.Reset();
    SetGameplayInputMode(BuildMenuWidget || StartAttackButton.IsValid());
}

void ARaidIsComingPlayerController::SelectLight(ASearchlightZone* Zone)
{
    if (!IsValid(Zone) || !IsValid(Zone->Light)) return;
    if (ActiveLightNumber != Zone->Number) HideSwitchTraining();
    CancelBuildingPreview();
    ActiveLightNumber = Zone->Number;
    for (TActorIterator<ASearchlightZone> It(GetWorld()); It; ++It)
    {
        const bool bActive = *It == Zone;
        It->SetHighlight(bActive, false);
        if (IsValid(It->Light)) It->Light->SetPlayerControl(bActive);
    }

    // The camera rig already orbits the Capitol. Selecting its searchlight must
    // restore the original view, rather than pan to the ground beneath the tower.
    if (Zone->Number == 1)
    {
        if (LightCameraOffset.IsValid()) LightCameraOffset->ClearOffset();
        return;
    }

    if (!LightCameraOffset.IsValid() && PlayerCameraManager)
        LightCameraOffset = Cast<USearchlightCameraOffset>(
            PlayerCameraManager->AddNewCameraModifier(USearchlightCameraOffset::StaticClass()));
    if (LightCameraOffset.IsValid())
    {
        const UStaticMeshComponent* Model = Zone->Light->TowerMesh.Get();
        const FVector Center = Model && Model->GetStaticMesh()
            ? Model->Bounds.Origin : Zone->GetActorLocation();
        LightCameraOffset->CenterOn(Center);
    }
}

bool ARaidIsComingPlayerController::HandleLightKey(const FKey& Key)
{
    static const TArray<FKey> Digits = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
        EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
    const int32 Digit = Digits.IndexOfByKey(Key);
    const bool bForward = Key == EKeys::Right;
    if (Digit == INDEX_NONE && !bForward && Key != EKeys::Left) return false;

    TArray<ASearchlightZone*> Built;
    for (TActorIterator<ASearchlightZone> It(GetWorld()); It; ++It)
        if (IsValid(It->Light)) Built.Add(*It);
    if (Built.IsEmpty()) return false;
    Built.Sort([](const ASearchlightZone& A, const ASearchlightZone& B){ return A.Number < B.Number; });
    if (Digit != INDEX_NONE)
    {
        for (auto* Site : Built)
            if (Site->Number == Digit + 1) { SelectLight(Site); break; }
        return true;
    }
    if (bForward)
    {
        for (auto* Site : Built)
            if (Site->Number > ActiveLightNumber) { SelectLight(Site); return true; }
        SelectLight(Built[0]);
    }
    else
    {
        for (int32 I = Built.Num()-1; I >= 0; --I)
            if (Built[I]->Number < ActiveLightNumber) { SelectLight(Built[I]); return true; }
        SelectLight(Built.Last());
    }
    return true;
}
