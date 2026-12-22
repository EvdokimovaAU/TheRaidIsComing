#include "SearchlightZone.h"
#include "RICSoundEffects.h"
#include "Searchlight.h"
#include "DayNightManager.h"
#include "Construction/RICBuildZone.h"
#include "Construction/RICMoneyComponent.h"
#include "ProceduralMeshComponent.h"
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
    Pad->SetStaticMesh(Disc.Object);
    Pad->SetRelativeScale3D(FVector(2.6, 2.6, .08));
    Pad->SetRelativeLocation(FVector(0, 0, 6));
    Pad->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Pad->SetCollisionResponseToAllChannels(ECR_Ignore);
    Pad->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Pad->SetCanEverAffectNavigation(false);

    Ring = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("RangeOutline"));
    Ring->SetupAttachment(GetRootComponent());
    Ring->SetHiddenInGame(true);
    Ring->SetVisibility(false);
    Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ring->SetCanEverAffectNavigation(false);

    RangeRibbon = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RangeRibbon"));
    RangeRibbon->SetupAttachment(GetRootComponent());
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Surface(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (Surface.Succeeded())
    {
        Pad->SetMaterial(0, Surface.Object);
    }
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> OutlineMaterial(
        TEXT("/Game/Assets/Level/M_CapitolBeam.M_CapitolBeam"));
    if (OutlineMaterial.Succeeded()) RangeRibbon->SetMaterial(0, OutlineMaterial.Object);
    RangeRibbon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RangeRibbon->SetCanEverAffectNavigation(false);
    RangeRibbon->SetCastShadow(false);
    RangeRibbon->SetVisibility(false);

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
    Ring->SetVisibility(false);
    Label->SetText(FText::AsNumber(Number));
    PrepareMaterials();
    RebuildOutline();
    SetHighlight(Number == 1, false);
}

void ASearchlightZone::RebuildOutline()
{
    RangeRibbon->ClearAllMeshSections();
    const bool bBuilt = IsValid(Light);
    const FVector Center = GetActorLocation();
    const double Radius = FixedOutlineRadius > 0.0 ? FixedOutlineRadius :
        bBuilt ? Light->GetGroundCoverageRadius(Center.Z) :
        FMath::Sqrt(FMath::Max(0.0, FMath::Square(double(BeamRange)) - FMath::Square(double(LampHeight))));
    if (Radius <= 0.0) return;

    constexpr int32 Segments = 192;
    constexpr double GroundClearance = 16.0;
    constexpr double HalfWidth = 10.0;
    TArray<FVector> Vertices;
    TArray<int32> Indices;
    TArray<FLinearColor> Colors;
    for (int32 Index = 0; Index < Segments; ++Index)
    {
        const double Angle = 2.0 * PI * Index / Segments;
        const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
        // Keep the ribbon on one plane. Traces against scenery pulled individual
        // segments onto props, while the thin edges shimmered when zooming out.
        const FVector Point = Center + Direction * Radius + FVector(0.0, 0.0, GroundClearance);
        for (double Offset : {-HalfWidth, 0.0, HalfWidth})
        {
            Vertices.Add(GetActorTransform().InverseTransformPosition(Point + Direction * Offset));
            Colors.Add(FLinearColor(1.f, 0.76f, 0.12f, Offset == 0.0 ? 0.22f : 0.f));
        }
    }
    for (int32 Index = 0; Index < Segments; ++Index)
    {
        const int32 Start = Index * 3;
        const int32 End = ((Index + 1) % Segments) * 3;
        for (int32 Strip = 0; Strip < 2; ++Strip)
        {
            const int32 A = Start + Strip;
            const int32 B = End + Strip;
            Indices.Append({A, B, B + 1, A, B + 1, A + 1});
        }
    }
    RangeRibbon->CreateMeshSection_LinearColor(0, Vertices, Indices, {}, {}, Colors, {}, false, false);
}

void ASearchlightZone::BeginPlay()
{
    Super::BeginPlay();
    if (RangeRibbon->GetNumSections() == 0) RebuildOutline();
    PrepareMaterials();
    SetHighlight(Number == 1, false);
}

void ASearchlightZone::PrepareMaterials()
{
    if (IsValid(PadMaterial) && Pad->GetMaterial(0) == PadMaterial) return;
    PadMaterial = Pad->CreateDynamicMaterialInstance(0);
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
    if (!bBuilt) RangeRibbon->SetVisibility(bPreview);
}

void ASearchlightZone::SetAimOutlineVisible(bool bVisible)
{
    if (bShowAimOutline == bVisible) return;
    bShowAimOutline = bVisible;
    RangeRibbon->SetVisibility(bVisible && IsValid(Light) && Light->IsLightActive());
}

void ASearchlightZone::HandleNightStateChanged(bool bNight)
{
    const bool bDirectedSweep = IsValid(Light) && Light->UsesDirectedSweep();
    Pad->SetVisibility(bNight && !bDirectedSweep && bIsSelected && SelectionMaterial != nullptr);
    Label->SetVisibility(!bNight || !bDirectedSweep);
    RangeRibbon->SetVisibility(bNight && IsValid(Light) && bShowAimOutline);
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
    InstallTowerModel(*NewLight);
    NewLight->FinishSpawning(Placement);
    if (!IsValid(NewLight))
    {
        Money.AddMoney(Cost);
        return false;
    }
    Light = NewLight;
    RebuildOutline();
    RICSoundEffects::PlayAt(*NewLight, RICSoundEffects::EEffect::Construction);
    return true;
}

void ASearchlightZone::InstallTowerModel(ASearchlight& Searchlight)
{
    auto* Tower = Searchlight.TowerMesh.Get();
    if (DefaultTowerMesh && Tower->GetStaticMesh() != DefaultTowerMesh)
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
    if (!Tower->GetStaticMesh()) return;
    const FBoxSphereBounds Bounds = Tower->CalcBounds(Tower->GetComponentTransform());
    const FName LampSocket(TEXT("SearchlightOrigin"));
    const FVector Origin = Tower->DoesSocketExist(LampSocket)
        ? Tower->GetSocketLocation(LampSocket)
        : Bounds.Origin + FVector(0.0, 0.0, Bounds.BoxExtent.Z + 4.0);
    Searchlight.SpotLight->SetWorldLocation(Origin);
    BaseRadius = FMath::Max(BaseRadius, float(Bounds.BoxExtent.Size2D()) * 1.25f);
}
