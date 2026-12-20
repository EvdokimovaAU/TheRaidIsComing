#include "SearchlightZone.h"
#include "RICSoundEffects.h"
#include "Searchlight.h"
#include "DayNightManager.h"
#include "Construction/RICBuildZone.h"
#include "Construction/RICMoneyComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    constexpr float LampHeight = 400.f;
}

ASearchlightZone::ASearchlightZone()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Pad = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pad"));
    Pad->SetupAttachment(GetRootComponent());
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Disc(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Tower(
        TEXT("/Game/Assets/Buildings/Spotlight.Spotlight"));
    DefaultTowerMesh = Tower.Object;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> TowerPanel(
        TEXT("/Game/Assets/Buildings/Fence.Fence"));
    TowerPanelMesh = TowerPanel.Object;
    Pad->SetStaticMesh(Disc.Object);
    Pad->SetRelativeScale3D(FVector(2.6, 2.6, .08));
    Pad->SetRelativeLocation(FVector(0, 0, 6));
    Pad->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Pad->SetCollisionResponseToAllChannels(ECR_Ignore);
    Pad->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Pad->SetCanEverAffectNavigation(false);

    Ring = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("RangeOutline"));
    Ring->SetupAttachment(GetRootComponent());
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    Ring->SetStaticMesh(Cube.Object);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Surface(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (Surface.Succeeded())
    {
        Pad->SetMaterial(0, Surface.Object);
    }
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> OutlineMaterial(
        TEXT("/Engine/EngineDebugMaterials/LevelColorationUnlitMaterial.LevelColorationUnlitMaterial"));
    if (OutlineMaterial.Succeeded()) Ring->SetMaterial(0, OutlineMaterial.Object);
    Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ring->SetCanEverAffectNavigation(false);
    Ring->SetCastShadow(false);
    Ring->SetVisibility(false);

    Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Number"));
    Label->SetupAttachment(GetRootComponent());
    Label->SetRelativeLocation(FVector(70, 0, 14));
    Label->SetRelativeRotation(FRotator(90, 0, 0));
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetVerticalAlignment(EVRTA_TextCenter);
    Label->SetWorldSize(60.f);
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LightClass = ASearchlight::StaticClass();
}

void ASearchlightZone::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Label->SetText(FText::AsNumber(Number));
    PrepareMaterials();
    RebuildOutline();
    SetHighlight(Number == 1, false);
}

void ASearchlightZone::RebuildOutline()
{
    Ring->ClearInstances();
    const bool bBuilt = IsValid(Light);
    const bool bDirectedSweep = bBuilt && Light->UsesDirectedSweep();
    const FVector Center = GetActorLocation();
    const double Radius = FixedOutlineRadius > 0.0 ? FixedOutlineRadius :
        bBuilt ? Light->GetGroundCoverageRadius(Center.Z) :
        FMath::Sqrt(FMath::Max(0.0, FMath::Square(double(BeamRange)) - FMath::Square(double(LampHeight))));
    if (Radius <= 0.0) return;

    FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(SearchlightRingGround), false, this);
    if (bBuilt) GroundQuery.AddIgnoredActor(Light);
    const int32 Segments = bDirectedSweep ? 192 : 96;
    TArray<FVector> Points;
    Points.Reserve(Segments);
    for (int32 Index = 0; Index < Segments; ++Index)
    {
        const double Angle = 2.0 * PI * Index / Segments;
        const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
        FVector Point = Center + Direction * Radius;
        if (bDirectedSweep)
        {
            FHitResult Ground;
            if (GetWorld()->LineTraceSingleByObjectType(Ground, Point + FVector(0.0, 0.0, 800.0),
                Point - FVector(0.0, 0.0, 1500.0), FCollisionObjectQueryParams(ECC_WorldStatic), GroundQuery))
            {
                Point.Z = Ground.ImpactPoint.Z;
            }
        }
        Points.Add(GetActorTransform().InverseTransformPosition(Point + FVector(0.0, 0.0, 10.0)));
    }
    for (int32 Index = 0; Index < Segments; ++Index)
    {
        const FVector& Start = Points[Index];
        const FVector& End = Points[(Index + 1) % Segments];
        const FVector Segment = End - Start;
        Ring->AddInstance(FTransform(Segment.Rotation(), (Start + End) * 0.5,
            FVector((Segment.Size() + 2.0) / 100.0, bDirectedSweep ? 0.07 : 0.30, 0.04)));
    }
}

void ASearchlightZone::BeginPlay()
{
    Super::BeginPlay();
    if (Ring->GetInstanceCount() == 0) RebuildOutline();
    PrepareMaterials();
    SetHighlight(Number == 1, false);
}

void ASearchlightZone::PrepareMaterials()
{
    if (IsValid(PadMaterial) && Pad->GetMaterial(0) == PadMaterial) return;
    PadMaterial = Pad->CreateDynamicMaterialInstance(0);
    if (auto* Outline = Ring->CreateDynamicMaterialInstance(0))
    {
        Outline->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.05f, 2.f, 4.f));
    }
}

void ASearchlightZone::SetHighlight(bool bSelected, bool bPreview)
{
    const bool bBuilt = IsValid(Light);
    if (bSelected && bBuilt && !Light->UsesDirectedSweep() && !SelectionMaterial)
    {
        UMaterialInterface* MeshMaterial = nullptr;
        for (TActorIterator<ARICBuildZone> It(GetWorld()); It; ++It)
        {
            if (It->HighlightMaterial)
            {
                SelectionMaterial = It->HighlightMaterial;
                break;
            }
            if (!MeshMaterial && It->HighlightMesh)
                MeshMaterial = It->HighlightMesh->GetMaterial(0);
        }
        if (!SelectionMaterial) SelectionMaterial = MeshMaterial;
        if (!SelectionMaterial)
            UE_LOG(LogTemp, Warning, TEXT("No RICBuildZone highlight material on %s"), *GetName());
    }
    if (bBuilt)
    {
        // Keep the pad pickable even when its visual highlight is hidden.
        bIsSelected = bSelected;

        ADayNightManager* Cycle = Light->DayNightManager;
        if (IsValid(Cycle))
        {
            Cycle->OnNightStateChanged.AddUniqueDynamic(
                this, &ASearchlightZone::HandleNightStateChanged);
        }
        HandleNightStateChanged(IsValid(Cycle) && Cycle->IsNight());
        if (bSelected && SelectionMaterial) Pad->SetMaterial(0, SelectionMaterial);
        Pad->SetRelativeScale3D(FVector(BaseRadius / 50.f, BaseRadius / 50.f, .01));
        Pad->SetRelativeLocation(FVector(0, 0, 2));
        Pad->SetCastShadow(false);
    }
    else if (PadMaterial)
        PadMaterial->SetVectorParameterValue(TEXT("Color"), bPreview
            ? FLinearColor(.05f, 2.f, 4.f) : FLinearColor(.28f, .32f, .36f));
    if (!bBuilt) Ring->SetVisibility(bPreview);
}

void ASearchlightZone::SetAimOutlineVisible(bool bVisible)
{
    if (bShowAimOutline == bVisible) return;
    bShowAimOutline = bVisible;
    Ring->SetVisibility(bVisible && IsValid(Light) && Light->IsLightActive());
}

void ASearchlightZone::HandleNightStateChanged(bool bNight)
{
    const bool bDirectedSweep = IsValid(Light) && Light->UsesDirectedSweep();
    Pad->SetVisibility(bNight && !bDirectedSweep && bIsSelected && SelectionMaterial != nullptr);
    Label->SetVisibility(!bNight || !bDirectedSweep);
    Ring->SetVisibility(bNight && IsValid(Light) && bShowAimOutline);
}
bool ASearchlightZone::CanBuild(const URICMoneyComponent& Money) const
{
    if (!GetWorld() || Number < 2 || IsValid(Light) || !LightClass ||
        LightClass->HasAnyClassFlags(CLASS_Abstract) || !Money.CanAfford(ConstructionCost))
        return false;
    for (TActorIterator<ASearchlightZone> It(GetWorld()); It; ++It)
        if (*It != this && It->Number == Number) return false;
    return true;
}

bool ASearchlightZone::Build(URICMoneyComponent& Money)
{
    if (!CanBuild(Money)) return false;
    const int32 Cost = ConstructionCost;
    if (!Money.TrySpend(Cost)) return false;

    const FTransform Placement(GetActorRotation(), GetActorLocation());
    auto* NewLight = GetWorld()->SpawnActorDeferred<ASearchlight>(LightClass, Placement, this,
        nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!NewLight)
    {
        Money.AddMoney(Cost);
        return false;
    }
    NewLight->ZoneNumber = Number;
    NewLight->bUseCapitolSearchlight = false;
    NewLight->MaxRange = BeamRange;
    NewLight->ZoneMarker = this;
    NewLight->SpotLight->SetRelativeLocation(FVector(0, 0, LampHeight + 4.f));
    NewLight->FinishSpawning(Placement);
    if (!IsValid(NewLight))
    {
        Money.AddMoney(Cost);
        return false;
    }
    InstallTowerModel(*NewLight);
    Light = NewLight;
    RebuildOutline();
    RICSoundEffects::PlayAt(*NewLight, RICSoundEffects::EEffect::Construction);
    return true;
}

void ASearchlightZone::InstallTowerModel(ASearchlight& Searchlight)
{
    if (TowerPanelMesh)
    {
        constexpr double HalfWidth = 105.0;
        const FBoxSphereBounds Bounds = TowerPanelMesh->GetBounds();
        auto* Tower = NewObject<UInstancedStaticMeshComponent>(&Searchlight, TEXT("SearchlightTowerPanels"));
        Searchlight.AddInstanceComponent(Tower);
        Tower->SetupAttachment(Searchlight.GetRootComponent());
        Tower->SetStaticMesh(TowerPanelMesh);
        Tower->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Tower->SetCollisionResponseToAllChannels(ECR_Ignore);
        Tower->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Tower->SetCanEverAffectNavigation(false);
        const FVector WallScale(0.5, HalfWidth / FMath::Max(1.0, Bounds.BoxExtent.Y),
            LampHeight * 0.5 / FMath::Max(1.0, Bounds.BoxExtent.Z));
        const double WallHalfThickness = WallScale.X * Bounds.BoxExtent.X;
        for (int32 Side = 0; Side < 4; ++Side)
        {
            const FRotator Rotation(0.0, Side * 90.0, 0.0);
            const FVector WallCenter(HalfWidth - WallHalfThickness, 0.0, LampHeight * 0.5);
            Tower->AddInstance(FTransform(Rotation, Rotation.RotateVector(WallCenter - Bounds.Origin * WallScale),
                WallScale));
        }
        const FRotator PlatformRotation(90.0, 0.0, 0.0);
        const FVector PlatformScale(0.5, WallScale.Y, HalfWidth / FMath::Max(1.0, Bounds.BoxExtent.Z));
        const FVector PlatformCenter(0.0, 0.0, LampHeight - WallHalfThickness);
        Tower->AddInstance(FTransform(PlatformRotation,
            PlatformCenter - PlatformRotation.RotateVector(Bounds.Origin * PlatformScale), PlatformScale));
        Tower->RegisterComponent();
        Searchlight.TowerMesh->SetStaticMesh(nullptr);
        BaseRadius = FMath::Max(BaseRadius, float(FMath::Sqrt(2.0) * HalfWidth));
        return;
    }

    auto* Tower = Searchlight.TowerMesh.Get();
    if (!Tower->GetStaticMesh())
    {
        Tower->SetStaticMesh(DefaultTowerMesh);
        if (DefaultTowerMesh)
        {
            const FBoxSphereBounds MeshBounds = DefaultTowerMesh->GetBounds();
            const double Scale = LampHeight / FMath::Max(1.0, MeshBounds.BoxExtent.Z * 2.0);
            Tower->SetRelativeScale3D(FVector(Scale));
            Tower->SetRelativeLocation(FVector(0, 0, (MeshBounds.BoxExtent.Z - MeshBounds.Origin.Z) * Scale));
        }
        Tower->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Tower->SetCollisionResponseToAllChannels(ECR_Ignore);
        Tower->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Tower->SetCanEverAffectNavigation(false);
    }
    const FBoxSphereBounds Bounds = Tower->Bounds;
    BaseRadius = FMath::Max(BaseRadius, float(Bounds.BoxExtent.Size2D()) * 1.25f);
}
