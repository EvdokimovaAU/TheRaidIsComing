#include "UI/RICOverheadHealthBar.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/Actor.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

URICOverheadHealthBar::URICOverheadHealthBar()
{
    static ConstructorHelpers::FObjectFinder<UObject> Base(TEXT("/Game/Assets/UI/Buttons/Menu_Sprite_6.Menu_Sprite_6"));
    static ConstructorHelpers::FObjectFinder<UObject> Green(TEXT("/Game/Assets/UI/Buttons/Menu_Sprite_10.Menu_Sprite_10"));
    static ConstructorHelpers::FObjectFinder<UObject> Red(TEXT("/Game/Assets/UI/Buttons/Menu_Sprite_11.Menu_Sprite_11"));
    Frame.SetResourceObject(Base.Object);
    FriendlyFill.SetResourceObject(Green.Object);
    EnemyFill.SetResourceObject(Red.Object);
    SetWidgetSpace(EWidgetSpace::Screen);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetCanEverAffectNavigation(false);
    SetPivot(FVector2D(0.5f, 1.f));
}

void URICOverheadHealthBar::Attach(AActor* Owner, FVector WorldAnchor, FIntPoint Size,
    TAttribute<FVector2D> Health, bool bFriendly, bool bBarrier)
{
    if (Owner->GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    auto* Bar = NewObject<URICOverheadHealthBar>(Owner);
    Owner->AddInstanceComponent(Bar);
    Bar->SetupAttachment(Owner->GetRootComponent());
    Bar->SetRelativeLocation(Owner->GetActorTransform().InverseTransformPosition(WorldAnchor));
    const float LabelWidth = bBarrier ? 125.f : 72.f;
    Bar->SetDrawSize(FVector2D(Size.X + LabelWidth, FMath::Max(20, Size.Y)));
    Bar->SetPivot(FVector2D(Size.X * 0.5f / (Size.X + LabelWidth), bBarrier ? 2.1f : 1.f));
    TSharedRef<SWidget> HealthWidget =
        SNew(SHorizontalBox).Visibility_Lambda([Health]()
        {
            return Health.Get().X > 0.0 ? EVisibility::HitTestInvisible : EVisibility::Hidden;
        })
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(Size.X).HeightOverride(Size.Y)
            [
                SNew(SOverlay)
                + SOverlay::Slot()[SNew(SImage).Image(&Bar->Frame)]
                + SOverlay::Slot().Padding(2).HAlign(HAlign_Left)
                [
                    SNew(SBox).WidthOverride_Lambda([Health, Size]()
                    {
                        const FVector2D HP = Health.Get();
                        return FOptionalSize((Size.X - 4) * (HP.Y > 0 ? FMath::Clamp(HP.X / HP.Y, 0., 1.) : 0.));
                    })
                    [
                        SNew(SImage).Image(bFriendly || bBarrier ? &Bar->FriendlyFill : &Bar->EnemyFill)
                    ]
                ]
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(4, 0).VAlign(VAlign_Center)
        [
            SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
            .ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(FLinearColor::Black)
            .Text_Lambda([Bar, Health, bBarrier]()
            {
                const FVector2D HP = Health.Get();
                const double MaxHP = FMath::Max(0.0, HP.Y);
                const FIntPoint DisplayedHP(FMath::CeilToInt32(FMath::Clamp(HP.X, 0.0, MaxHP)),
                    FMath::CeilToInt32(MaxHP));
                if (!Bar->CachedDisplayedHP.IsSet() || Bar->CachedDisplayedHP.GetValue() != DisplayedHP)
                {
                    const FText Value = FText::FromString(FString::Printf(TEXT("%d/%d"), DisplayedHP.X, DisplayedHP.Y));
                    Bar->CachedHealthText = bBarrier
                        ? FText::Format(NSLOCTEXT("Health", "Barrier", "Купол {0}"), Value) : Value;
                    Bar->CachedDisplayedHP = DisplayedHP;
                }
                return Bar->CachedHealthText;
            })
        ];

    if (UGameViewportClient* Viewport = bFriendly ? Owner->GetWorld()->GetGameViewport() : nullptr)
    {
        Bar->FixedHealthOverlay = SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
            + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 20, 0, 0)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0).VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Text(NSLOCTEXT("Health", "Capitol", "Капитолий"))
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    .ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(FLinearColor::Black)
                ]
                + SHorizontalBox::Slot().AutoWidth()[HealthWidget]
            ];
        Viewport->AddViewportWidgetContent(Bar->FixedHealthOverlay.ToSharedRef(), 0);
    }
    else
    {
        Bar->SetSlateWidget(HealthWidget);
    }
    Bar->RegisterComponent();
}

void URICOverheadHealthBar::OnUnregister()
{
    if (FixedHealthOverlay.IsValid())
    {
        if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
        {
            Viewport->RemoveViewportWidgetContent(FixedHealthOverlay.ToSharedRef());
        }
        FixedHealthOverlay.Reset();
    }
    Super::OnUnregister();
}
