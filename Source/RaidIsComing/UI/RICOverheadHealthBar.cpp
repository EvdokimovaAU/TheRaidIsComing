#include "UI/RICOverheadHealthBar.h"
#include "AI/EnemyAI.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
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
    Bar->Health = Health;
    Bar->bVisibleInLayout = bFriendly;
    Owner->AddInstanceComponent(Bar);
    Bar->SetupAttachment(Owner->GetRootComponent());
    Bar->SetRelativeLocation(Owner->GetActorTransform().InverseTransformPosition(WorldAnchor));
    const float LabelWidth = bBarrier ? 125.f : 72.f;
    Bar->SetDrawSize(FVector2D(Size.X + LabelWidth, FMath::Max(20, Size.Y)));
    const float HorizontalPivot = bFriendly ? 0.5f : Size.X * 0.5f / (Size.X + LabelWidth);
    Bar->SetPivot(FVector2D(HorizontalPivot, bBarrier ? 2.1f : 1.f));
    TSharedRef<SWidget> HealthWidget =
        SNew(SHorizontalBox).Visibility_Lambda([Bar, Health]()
        {
            return Bar->bVisibleInLayout && Health.Get().X > 0.0
                ? EVisibility::HitTestInvisible : EVisibility::Hidden;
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

    Bar->SetSlateWidget(HealthWidget);
    Bar->RegisterComponent();
}

void URICOverheadHealthBar::UpdateLayout(APlayerController& Controller)
{
    struct FProjectedBar
    {
        URICOverheadHealthBar* Bar;
        FBox2D Bounds;
        double CursorDistanceSquared;
    };
    TArray<FProjectedBar, TInlineAllocator<32>> Bars;
    const FVector2D Cursor = UWidgetLayoutLibrary::GetMousePositionOnViewport(&Controller);

    for (TActorIterator<AEnemyAI> It(Controller.GetWorld()); It; ++It)
    {
        TInlineComponentArray<URICOverheadHealthBar*, 2> Components(*It);
        for (URICOverheadHealthBar* Bar : Components)
        {
            Bar->bVisibleInLayout = false;
            FVector2D Anchor;
            if (Bar->Health.Get().X <= 0.0 ||
                !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                    &Controller, Bar->GetComponentLocation(), Anchor, true))
                continue;

            const FVector2D Size(Bar->GetDrawSize());
            const FVector2D TopLeft = Anchor - Size * Bar->GetPivot();
            constexpr double Padding = 3.0;
            const FBox2D Bounds(TopLeft - FVector2D(Padding), TopLeft + Size + FVector2D(Padding));
            Bars.Add({Bar, Bounds, FVector2D::DistSquared(Cursor, Anchor)});
        }
    }

    // When enemies bunch up, moving the cursor lets the player inspect a specific one.
    Bars.Sort([](const FProjectedBar& A, const FProjectedBar& B)
    {
        if (A.CursorDistanceSquared == B.CursorDistanceSquared)
            return A.Bar->GetUniqueID() < B.Bar->GetUniqueID();
        return A.CursorDistanceSquared < B.CursorDistanceSquared;
    });

    TArray<FBox2D, TInlineAllocator<32>> VisibleBounds;
    for (const FProjectedBar& Entry : Bars)
    {
        if (VisibleBounds.ContainsByPredicate([&Entry](const FBox2D& Other)
            { return Other.Intersect(Entry.Bounds); }))
            continue;

        Entry.Bar->bVisibleInLayout = true;
        VisibleBounds.Add(Entry.Bounds);
    }
}
