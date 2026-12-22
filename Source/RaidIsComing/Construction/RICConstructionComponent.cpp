#include "RICConstructionComponent.h"
#include "RICSoundEffects.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "RICBuilding.h"
#include "RICBuildZone.h"
#include "RICPlacementMath.h"
#include "RICMoneyComponent.h"
#include "RICPassage.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"

namespace
{
    FTransform GetBarrierMeshTransform(const UStaticMeshComponent& Mesh, const FTransform& Placement)
    {
        return FTransform(
            Placement.GetRotation() * Mesh.GetRelativeRotation().Quaternion(),
            Placement.GetLocation() + Placement.GetRotation().RotateVector(Mesh.GetRelativeLocation()),
            Placement.GetScale3D());
    }

    const UStaticMeshComponent* GetBuildingMesh(TSubclassOf<ARICBuilding> BuildingClass)
    {
        const ARICBuilding* Defaults = BuildingClass.GetDefaultObject();
        const UStaticMeshComponent* Mesh = Defaults ? Defaults->BuildingMesh.Get() : nullptr;
        return Mesh && Mesh->GetStaticMesh() ? Mesh : nullptr;
    }

    FBoxSphereBounds GetMeshBoundsAtScale(const UStaticMeshComponent& Mesh, const FVector& Scale)
    {
        return Mesh.CalcBounds(FTransform(Mesh.GetRelativeRotation().Quaternion(),
            Mesh.GetRelativeLocation(), Scale));
    }

    // Проекция локального bounding box меша на плоскость XY.
    // Полуоси сохраняют поворот и масштаб вместо расширения до мирового AABB.
    struct FBuildingFootprint
    {
        FVector2D Center;
        FVector2D HalfAxes[3];
    };

    bool MakeBuildingFootprint(
        const UStaticMeshComponent* Mesh,
        const FTransform& Transform,
        FBuildingFootprint& Out)
    {
        if (!IsValid(Mesh) || !Mesh->GetStaticMesh()
            || Transform.ContainsNaN())
        {
            return false;
        }

        const FBoxSphereBounds Local = Mesh->CalcBounds(FTransform::Identity);
        if (Local.Origin.ContainsNaN() || Local.BoxExtent.ContainsNaN()
            || Local.BoxExtent.X <= 0.0 || Local.BoxExtent.Y <= 0.0)
        {
            return false;
        }

        const FVector Center = Transform.TransformPosition(Local.Origin);
        Out.Center = FVector2D(Center.X, Center.Y);
        const FVector LocalHalfAxes[3] = {
            FVector(Local.BoxExtent.X, 0.0, 0.0),
            FVector(0.0, Local.BoxExtent.Y, 0.0),
            FVector(0.0, 0.0, Local.BoxExtent.Z)
        };
        for (int32 Index = 0; Index < 3; ++Index)
        {
            const FVector Axis = Transform.TransformVector(LocalHalfAxes[Index]);
            Out.HalfAxes[Index] = FVector2D(Axis.X, Axis.Y);
        }
        return true;
    }

    bool FootprintsOverlap(
        const FBuildingFootprint& A,
        const FBuildingFootprint& B)
    {
        constexpr double ContactTolerance = 0.001;
        const FVector2D Delta = B.Center - A.Center;

        // SAT: достаточно найти одну ось, на которой площади разделены.
        // Для горизонтальных мешей это обычная проверка двух OBB.
        // Проекция третьей полуоси учитывает также наклон меша.
        for (int32 Shape = 0; Shape < 2; ++Shape)
        {
            const FBuildingFootprint& Source = Shape == 0 ? A : B;
            for (int32 Edge = 0; Edge < 3; ++Edge)
            {
                const FVector2D HalfAxis = Source.HalfAxes[Edge];
                const double Length = HalfAxis.Size();
                if (Length <= 1.e-8)
                {
                    continue;
                }
                const FVector2D Axis(-HalfAxis.Y / Length, HalfAxis.X / Length);
                double RadiusA = 0.0;
                double RadiusB = 0.0;
                for (int32 Index = 0; Index < 3; ++Index)
                {
                    RadiusA += FMath::Abs(FVector2D::DotProduct(A.HalfAxes[Index], Axis));
                    RadiusB += FMath::Abs(FVector2D::DotProduct(B.HalfAxes[Index], Axis));
                }
                const double Distance = FMath::Abs(FVector2D::DotProduct(Delta, Axis));
                if (Distance >= RadiusA + RadiusB - ContactTolerance)
                {
                    // Касание разрешено.
                    return false;
                }
            }
        }
        return true;
    }

    bool IsSupportedZone(const ARICBuildZone& Zone)
    {
        // Зона должна быть горизонтальной.
        // Поворот вокруг вертикальной оси разрешён.
        return Zone.GetActorScale3D().Equals(
            FVector::OneVector, 0.0001)
            && Zone.GetActorUpVector().Equals(
                FVector::UpVector, 0.0001);
    }

    bool FindPositionInZone(
        const ARICBuildZone& Zone,
        const FVector2D& FootprintHalfSize,
        const FVector& WantedCenter,
        FVector& OutCenter)
    {
        if (!IsSupportedZone(Zone))
        {
            return false;
        }

        const FTransform Transform = Zone.GetActorTransform();

        const FVector LocalWanted =
            Transform.InverseTransformPosition(WantedCenter);

        const FVector LocalX =
            Transform.InverseTransformVectorNoScale(
                FVector::ForwardVector);

        const FVector LocalY =
            Transform.InverseTransformVectorNoScale(
                FVector::RightVector);

        RICPlacement::FRegion Region;

        Region.bRing =
            Zone.ZoneShape == ERICBuildZoneShape::RingSector;

        Region.ZoneHalf = Zone.HalfSize;
        Region.BuildingHalf = FootprintHalfSize;

        Region.AxisX = FVector2D(LocalX.X, LocalX.Y);
        Region.AxisY = FVector2D(LocalY.X, LocalY.Y);

        Region.Inner = Zone.InnerRadius;
        Region.Outer = Zone.OuterRadius;
        Region.StartDegrees = Zone.StartAngleDegrees;
        Region.ArcDegrees = Zone.ArcAngleDegrees;

        FVector2D LocalResult;

        if (!RICPlacement::FindNearest(
            Region,
            FVector2D(LocalWanted.X, LocalWanted.Y),
            LocalResult))
        {
            return false;
        }

        OutCenter = Transform.TransformPosition(
            FVector(LocalResult.X, LocalResult.Y, 0.0));

        return true;
    }

    bool IsPointInZone(const ARICBuildZone& Zone, const FVector& Point)
    {
        FVector NearestPoint;
        return FindPositionInZone(Zone, FVector2D::ZeroVector, Point, NearestPoint)
            && FVector2D(Point).Equals(FVector2D(NearestPoint), 0.001);
    }
}

URICConstructionComponent::URICConstructionComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;

    bAutoActivate = false;
}

bool URICConstructionComponent::StartPreview(
    TSubclassOf<ARICBuilding> BuildingClass)
{
    APlayerController* Controller =
        Cast<APlayerController>(GetOwner());

    UWorld* World = GetWorld();

    if (!Controller
        || !Controller->IsLocalController()
        || !World
        || !BuildingClass)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Cannot start construction preview: invalid controller or building class."));

        return false;
    }

    const ARICBuilding* Defaults =
        BuildingClass->GetDefaultObject<ARICBuilding>();

    const UStaticMeshComponent* SourceMesh =
        Defaults ? Defaults->BuildingMesh.Get() : nullptr;

    if (!SourceMesh || !SourceMesh->GetStaticMesh())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Cannot start construction preview: BuildingMesh has no static mesh."));

        return false;
    }



    CancelPreview();

    FActorSpawnParameters SpawnParams;

    SpawnParams.Owner = Controller;
    SpawnParams.ObjectFlags |= RF_Transient;
    SpawnParams.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    PreviewActor = World->SpawnActor<AStaticMeshActor>(
        AStaticMeshActor::StaticClass(),
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        SpawnParams);

    if (!PreviewActor)
    {
        return false;
    }

    PreviewActor->SetActorHiddenInGame(true);
    PreviewActor->SetActorEnableCollision(false);
    PreviewActor->SetCanBeDamaged(false);

    UStaticMeshComponent* Mesh =
        PreviewActor->GetStaticMeshComponent();

    Mesh->SetMobility(EComponentMobility::Movable);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCastShadow(false);
    // The placement preview uses a translucent material, which Nanite does not support.
    Mesh->bDisallowNanite = true;

    Mesh->SetStaticMesh(SourceMesh->GetStaticMesh());

    // Масштаб меша из класса постройки.
    PreviewActor->SetActorScale3D(
        SourceMesh->GetRelativeScale3D());

    for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
    {
        UMaterialInterface* Material = PreviewMaterial
            ? PreviewMaterial.Get()
            : SourceMesh->GetMaterial(Index);

        Mesh->SetMaterial(Index, Material);
    }

    const FBoxSphereBounds Bounds =
        Mesh->CalcBounds(Mesh->GetComponentTransform());

    FootprintHalfSize = FVector2D(
        Bounds.BoxExtent.X,
        Bounds.BoxExtent.Y);

    if (FootprintHalfSize.ContainsNaN()
        || FootprintHalfSize.X <= 0.0
        || FootprintHalfSize.Y <= 0.0)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Cannot start construction preview: invalid mesh dimensions."));

        CancelPreview();
        return false;
    }

    // Учитываем меши, у которых pivot находится не в центре.
    PreviewCenterOffset =
        Bounds.Origin - PreviewActor->GetActorLocation();

    PreviewHeightOffset =
        Bounds.BoxExtent.Z - PreviewCenterOffset.Z;

    SelectedType = Defaults->BuildingType;
    SelectedBuildingClass = BuildingClass;

    for (TActorIterator<ARICBuildZone> It(World); It; ++It)
    {
        if (It->IsBuildingAllowed(SelectedType)
            && !IsSupportedZone(**It))
        {
            UE_LOG(
                LogTemp,
                Warning,
                TEXT("Build zone %s must have Scale 1,1,1 and no Pitch/Roll."),
                *It->GetName());
        }
    }

    UpdateZoneHighlights(true);

    SetComponentTickEnabled(true);
    UpdatePreviewPosition();

    if (!bHasValidZonePosition && SelectedType != ERICBuildingType::Barrier)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Preview has no valid zone position. Check zone size, transform and cursor position."));
    }

    return true;
}

void URICConstructionComponent::CancelPreview()
{
    SetComponentTickEnabled(false);
    bPreviewFrozen = false;

    bHasValidZonePosition = false;

    if (IsValid(PreviewActor.Get()))
    {
        PreviewActor->Destroy();
    }

    PreviewActor = nullptr;
    SelectedBuildingClass = nullptr;

    UpdateZoneHighlights(false);
    SelectedPassage.Reset();
    HidePassageHighlights();
}

bool URICConstructionComponent::IsBuildingMode() const
{
    return IsValid(PreviewActor.Get());
}

bool URICConstructionComponent::HasValidZonePosition() const
{
    return IsBuildingMode() && bHasValidZonePosition;
}

AActor* URICConstructionComponent::GetConstructionTargetUnderCursor(
    TSubclassOf<ARICBuilding> TowerClass,
    TSubclassOf<ARICBuilding> BarrierClass) const
{
    UWorld* World = GetWorld();
    const APlayerController* Controller = Cast<APlayerController>(GetOwner());
    if (!World || !Controller || !Controller->IsLocalController())
    {
        return nullptr;
    }

    FVector RayOrigin = FVector::ZeroVector;
    FVector RayDirection = FVector::ZeroVector;
    if (!Controller->DeprojectMousePositionToWorld(RayOrigin, RayDirection)
        || FMath::Abs(RayDirection.Z) <= 0.000001)
    {
        return nullptr;
    }
    double ClosestDistance = TNumericLimits<double>::Max();
    AActor* Target = nullptr;

    const UStaticMeshComponent* BarrierMesh = GetBuildingMesh(BarrierClass);
    const FVector BarrierScale = BarrierMesh ? BarrierMesh->GetRelativeScale3D() : FVector::OneVector;
    const FBoxSphereBounds BarrierBounds = BarrierMesh
        ? GetMeshBoundsAtScale(*BarrierMesh, BarrierScale)
        : FBoxSphereBounds(ForceInit);
    for (TActorIterator<ARICPassage> It(World); It; ++It)
    {
        ARICPassage& Passage = **It;
        FTransform Placement;
        const double Distance = (Passage.GetActorLocation().Z - RayOrigin.Z) / RayDirection.Z;
        if (Distance < 0.0 || Distance >= ClosestDistance)
        {
            continue;
        }
        const FVector Local = Passage.GetActorTransform().InverseTransformPosition(
            RayOrigin + RayDirection * Distance);
        if (FMath::Abs(Local.X) <= Passage.HalfSize.X && FMath::Abs(Local.Y) <= Passage.HalfSize.Y
            && BarrierMesh && GetBarrierTransform(Passage, *BarrierMesh, BarrierScale, BarrierBounds, Placement))
        {
            ClosestDistance = Distance;
            Target = &Passage;
        }
    }

    const UStaticMeshComponent* TowerMesh = GetBuildingMesh(TowerClass);
    const ARICBuilding* Tower = TowerClass.GetDefaultObject();
    const FVector TowerExtent = TowerMesh
        ? GetMeshBoundsAtScale(*TowerMesh, TowerMesh->GetRelativeScale3D()).BoxExtent
        : FVector::ZeroVector;
    for (TActorIterator<ARICBuildZone> It(World); It; ++It)
    {
        ARICBuildZone& Zone = **It;
        FVector Center;
        if (!TowerMesh || !Zone.IsBuildingAllowed(Tower->BuildingType))
        {
            continue;
        }

        const double Distance = (Zone.GetActorLocation().Z - RayOrigin.Z) / RayDirection.Z;
        if (Distance < 0.0 || Distance >= ClosestDistance)
        {
            continue;
        }
        const FVector Point = RayOrigin + RayDirection * Distance;
        if (IsPointInZone(Zone, Point)
            && FindPositionInZone(Zone, FVector2D(TowerExtent), Zone.GetActorLocation(), Center))
        {
            ClosestDistance = Distance;
            Target = &Zone;
        }
    }
    return Target;
}

void URICConstructionComponent::SetPreviewHighlightTarget(AActor* Target)
{
    PreviewHighlightTarget = Target;
    if (IsBuildingMode())
    {
        UpdateZoneHighlights(true);
    }
}

void URICConstructionComponent::TickComponent(
    float DeltaTime,
    ELevelTick TickType,
    FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(
        DeltaTime,
        TickType,
        ThisTickFunction);

    if (!IsBuildingMode())
    {
        CancelPreview();
        return;
    }

    if (!bPreviewFrozen)
    {
        UpdatePreviewPosition();
    }
}

void URICConstructionComponent::UpdatePreviewPosition()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_UpdateConstructionPreview);

    bHasValidZonePosition = false;

    if (!IsBuildingMode())
    {
        return;
    }
    if (SelectedType == ERICBuildingType::Barrier)
    {
        UpdateBarrierPreviewPosition();
        return;
    }
    APlayerController* Controller =
        Cast<APlayerController>(GetOwner());

    UWorld* World = GetWorld();

    if (!Controller || !World)
    {
        PreviewActor->SetActorHiddenInGame(true);
        return;
    }

    FVector RayOrigin;
    FVector RayDirection;

    if (FixedGroundPosition.IsSet())
    {
        RayOrigin = FixedGroundPosition.GetValue() + FVector(0.0, 0.0, 100000.0);
        RayDirection = -FVector::UpVector;
    }
    else if (!Controller->DeprojectMousePositionToWorld(
        RayOrigin,
        RayDirection)
        || FMath::Abs(RayDirection.Z) < 0.000001)
    {
        PreviewActor->SetActorHiddenInGame(true);
        return;
    }

    double BestDistanceSquared = 1.e30;
    FVector BestLocation = FVector::ZeroVector;

    const auto EvaluateZone = [&](const ARICBuildZone* Zone, bool bCheckPointInZone)
    {
        if (!Zone->IsBuildingAllowed(SelectedType)
            || !IsSupportedZone(*Zone))
        {
            return;
        }

        // Пересечение луча курсора с плоскостью этой зоны.
        const double ZoneZ = Zone->GetActorLocation().Z;

        const double DistanceAlongRay =
            (ZoneZ - RayOrigin.Z) / RayDirection.Z;

        if (DistanceAlongRay < 0.0)
        {
            return;
        }

        const FVector CursorOnPlane =
            RayOrigin + RayDirection * DistanceAlongRay;

        if (bCheckPointInZone && !IsPointInZone(*Zone, CursorOnPlane))
        {
            return;
        }

        FVector WantedCenter = CursorOnPlane;

        // Сохранённая точка — центр основания, независимо от pivot меша.
        if (!FixedGroundPosition.IsSet())
        {
            WantedCenter.X += PreviewCenterOffset.X;
            WantedCenter.Y += PreviewCenterOffset.Y;
        }

        FVector ValidCenter;

        if (!FindPositionInZone(
            *Zone,
            FootprintHalfSize,
            WantedCenter,
            ValidCenter))
        {
            return;
        }

        const FVector CandidateLocation(
            ValidCenter.X - PreviewCenterOffset.X,
            ValidCenter.Y - PreviewCenterOffset.Y,
            ZoneZ + PreviewHeightOffset);

        // Выбранная башня должна помещаться без сдвига сохранённого центра.
        if (FixedGroundPosition.IsSet()
            && (!FVector2D(ValidCenter.X, ValidCenter.Y).Equals(
                FVector2D(FixedGroundPosition->X, FixedGroundPosition->Y), 0.01)
                || !FMath::IsNearlyEqual(ZoneZ, FixedGroundPosition->Z, 0.01)))
        {
            return;
        }

        const double DX =
            CandidateLocation.X - CursorOnPlane.X;

        const double DY =
            CandidateLocation.Y - CursorOnPlane.Y;

        const double DistanceSquared = DX * DX + DY * DY;

        if (DistanceSquared < BestDistanceSquared)
        {
            BestDistanceSquared = DistanceSquared;
            BestLocation = CandidateLocation;

            bHasValidZonePosition = true;
        }
    };

    if (PreviewHighlightTarget.IsExplicitlyNull())
    {
        for (TActorIterator<ARICBuildZone> It(World); It; ++It)
        {
            EvaluateZone(*It, false);
        }
    }
    else if (const ARICBuildZone* Zone = Cast<ARICBuildZone>(PreviewHighlightTarget.Get()))
    {
        if (Zone->GetWorld() == World && Zone->GetLevel() == World->PersistentLevel)
        {
            EvaluateZone(Zone, true);
        }
        else
        {
            // Keep the iterator's active-level filtering for streamed zones.
            for (TActorIterator<ARICBuildZone> It(World); It; ++It)
            {
                if (*It != Zone) continue;
                EvaluateZone(Zone, true);
                break;
            }
        }
    }

    const bool bHidePreview = !bHasValidZonePosition;
    if (PreviewActor->IsHidden() != bHidePreview)
    {
        PreviewActor->SetActorHiddenInGame(bHidePreview);
    }

    if (bHasValidZonePosition && PreviewActor->GetActorLocation() != BestLocation)
    {
        PreviewActor->SetActorLocation(BestLocation);
    }
}

void URICConstructionComponent::UpdateZoneHighlights(
    bool bEnabled)
{
    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    for (TActorIterator<ARICBuildZone> It(World); It; ++It)
    {
        ARICBuildZone* Zone = *It;

        bool bShow = false;

        if (bEnabled && Zone->IsBuildingAllowed(SelectedType)
            && (PreviewHighlightTarget.IsExplicitlyNull() || PreviewHighlightTarget.Get() == Zone))
        {
            FVector AnyValidCenter;

            // Подсвечиваем только зоны, куда постройка помещается.
            bShow = FindPositionInZone(
                *Zone,
                FootprintHalfSize,
                Zone->GetActorLocation(),
                AnyValidCenter);
        }

        Zone->SetHighlighted(bShow);
    }
}

void URICConstructionComponent::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    CancelPreview();

    Super::EndPlay(EndPlayReason);
}
bool URICConstructionComponent::HasBuildingOverlap(
    const UStaticMeshComponent* CandidateMesh,
    const FTransform& CandidateTransform,
    const ARICBuilding* IgnoredBuilding) const
{
    UWorld* World = GetWorld();
    FBuildingFootprint Candidate;
    if (!World || !MakeBuildingFootprint(CandidateMesh, CandidateTransform, Candidate))
    {
        return true;
    }

    for (TActorIterator<ARICBuilding> It(World); It; ++It)
    {
        ARICBuilding* Building = *It;
        if (!IsValid(Building) || Building == IgnoredBuilding
            || Building->IsActorBeingDestroyed())
        {
            continue;
        }
        const UStaticMeshComponent* OtherMesh = Building->BuildingMesh.Get();
        if (!IsValid(OtherMesh) || !OtherMesh->GetStaticMesh())
        {
            continue;
        }
        FBuildingFootprint Other;
        if (!MakeBuildingFootprint(OtherMesh, OtherMesh->GetComponentTransform(), Other)
            || FootprintsOverlap(Candidate, Other))
        {
            return true;
        }
    }
    return false;
}

bool URICConstructionComponent::FreezePreview(FVector& OutGroundPosition)
{
    if (bPreviewFrozen || !IsBuildingMode() || SelectedType == ERICBuildingType::Barrier)
    {
        return false;
    }
    UpdatePreviewPosition();
    if (!HasValidZonePosition())
    {
        return false;
    }
    OutGroundPosition = PreviewActor->GetActorLocation();
    OutGroundPosition.X += PreviewCenterOffset.X;
    OutGroundPosition.Y += PreviewCenterOffset.Y;
    OutGroundPosition.Z -= PreviewHeightOffset;
    bPreviewFrozen = true;
    SetComponentTickEnabled(false);
    PreviewActor->SetActorHiddenInGame(true);
    return true;
}

bool URICConstructionComponent::CanPlaceAt(
    TSubclassOf<ARICBuilding> BuildingClass, const FVector& GroundPosition) const
{
    const UWorld* World = GetWorld();
    const ARICBuilding* Defaults = BuildingClass.GetDefaultObject();
    const URICMoneyComponent* Money = GetOwner()
        ? GetOwner()->FindComponentByClass<URICMoneyComponent>() : nullptr;
    FVector AvailableCenter;
    if (!World || !Defaults || GroundPosition.ContainsNaN()
        || Defaults->BuildingType == ERICBuildingType::Barrier
        || !Money || !Money->CanAfford(Defaults->GetConstructionCost())
        || !FindAvailablePlacementPosition(BuildingClass, GroundPosition, AvailableCenter))
    {
        return false;
    }

    return true;
}

bool URICConstructionComponent::FindAvailablePlacementPosition(
    TSubclassOf<ARICBuilding> BuildingClass,
    const FVector& WantedCenter,
    FVector& OutCenter) const
{
    const UWorld* World = GetWorld();
    const ARICBuilding* Defaults = BuildingClass.GetDefaultObject();
    const UStaticMeshComponent* Mesh = GetBuildingMesh(BuildingClass);
    if (!World || !Defaults || !Mesh || WantedCenter.ContainsNaN()
        || Defaults->BuildingType == ERICBuildingType::Barrier)
    {
        return false;
    }

    const FVector Scale = Mesh->GetRelativeScale3D();
    const FBoxSphereBounds Bounds = GetMeshBoundsAtScale(*Mesh, Scale);
    const FVector2D HalfSize(Bounds.BoxExtent);
    if (Bounds.Origin.ContainsNaN() || HalfSize.ContainsNaN()
        || HalfSize.X <= 0.0 || HalfSize.Y <= 0.0)
    {
        return false;
    }

    double BestDistanceSquared = TNumericLimits<double>::Max();
    bool bFound = false;
    for (TActorIterator<ARICBuildZone> It(World); It; ++It)
    {
        const ARICBuildZone* Zone = *It;
        AActor* HighlightTarget = PreviewHighlightTarget.Get();
        if (!Zone->IsBuildingAllowed(Defaults->BuildingType)
            || (IsValid(HighlightTarget) && HighlightTarget != Zone)
            || !FMath::IsNearlyEqual(Zone->GetActorLocation().Z, WantedCenter.Z, 0.01))
        {
            continue;
        }

        FVector CandidateCenter;
        if (!FindPositionInZone(*Zone, HalfSize, WantedCenter, CandidateCenter))
            continue;

        // Keep the saved cursor point for ordinary towers. Mage towers can use
        // a nearby valid center because their larger footprint often reaches
        // a build-zone edge even when there is still room a few units inward.
        if (Defaults->BuildingType != ERICBuildingType::MageTower
            && !FVector2D(CandidateCenter).Equals(FVector2D(WantedCenter), 0.01))
        {
            continue;
        }

        const FVector Location = CandidateCenter - Bounds.Origin
            + FVector(0.0, 0.0, Bounds.BoxExtent.Z);
        if (HasBuildingOverlap(Mesh, FTransform(FQuat::Identity, Location, Scale)))
            continue;

        const double DistanceSquared = FVector::DistSquared2D(CandidateCenter, WantedCenter);
        if (DistanceSquared < BestDistanceSquared)
        {
            BestDistanceSquared = DistanceSquared;
            OutCenter = CandidateCenter;
            bFound = true;
        }
    }
    return bFound;
}

bool URICConstructionComponent::TryPlaceAt(
    TSubclassOf<ARICBuilding> BuildingClass, const FVector& GroundPosition)
{
    if (!bPreviewFrozen || GroundPosition.ContainsNaN())
    {
        return false;
    }
    FVector PlacementCenter;
    if (!FindAvailablePlacementPosition(BuildingClass, GroundPosition, PlacementCenter))
        return false;

    TGuardValue<TOptional<FVector>> FixedPositionGuard(
        FixedGroundPosition, TOptional<FVector>(PlacementCenter));
    if (!StartPreview(BuildingClass))
    {
        return RejectPlacement(NSLOCTEXT("Construction", "PreviewFailed", "Не удалось создать предпросмотр сооружения."));
    }
    SetComponentTickEnabled(false);
    PreviewActor->SetActorHiddenInGame(true);
    return TryPlacePreview();
}

bool URICConstructionComponent::RejectPlacement(const FText& Reason)
{
    RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::Error);
    OnPlacementRejected.Broadcast(Reason);
    return false;
}

bool URICConstructionComponent::TryPlaceBarrierAtPassage(
    ARICPassage* Passage, TSubclassOf<ARICBuilding> BuildingClass)
{
    UWorld* World = GetWorld();
    const ARICBuilding* Defaults = BuildingClass.GetDefaultObject();
    URICMoneyComponent* Money = GetOwner()
        ? GetOwner()->FindComponentByClass<URICMoneyComponent>()
        : nullptr;

    if (!World || !IsValid(Passage) || Passage->GetWorld() != World || !Passage->IsOpen()
        || !Defaults || !IsValid(Money)
        || Defaults->BuildingType != ERICBuildingType::Barrier)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: select an available passage and check the barrier class/money component."));
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierPassage", "Выберите свободный проход для преграды."));
    }

    FTransform PlacementTransform;
    if (!GetBarrierPlacementTransform(*Passage, BuildingClass, PlacementTransform))
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierFit", "Преграда не помещается в выбранном проходе."));

    const UStaticMeshComponent* BarrierMesh = GetBuildingMesh(BuildingClass);
    if (!BarrierMesh)
        return false;
    const FTransform FenceTransform = GetBarrierMeshTransform(*BarrierMesh, PlacementTransform);

    const int32 Cost = Defaults->GetConstructionCost();
    if (!Money->CanAfford(Cost))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: cost %d, balance %d."),
            Cost, Money->CurrentMoney);
        return RejectPlacement(NSLOCTEXT("Construction", "Rejected2", "Не хватает золота."));
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = GetOwner();
    SpawnParams.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::OverrideRootScale;

    ARICBuilding* Barrier = World->SpawnActor<ARICBuilding>(
        BuildingClass.Get(),
        FenceTransform,
        SpawnParams);

    if (!IsValid(Barrier) || Barrier->IsActorBeingDestroyed())
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: could not spawn barrier."));
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierSpawn", "Не удалось возвести преграду."));
    }

    UStaticMeshComponent* Mesh = Barrier->BuildingMesh.Get();
    if (!IsValid(Passage) || Passage->IsActorBeingDestroyed()
        || !Passage->IsOpen() || !IsValid(Money)
        || Barrier->BuildingType != ERICBuildingType::Barrier
        || !Mesh || !Mesh->GetStaticMesh())
    {
        Barrier->Destroy();
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: passage or spawned barrier is no longer valid."));
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierPassage", "Выберите свободный проход для преграды."));
    }

    // Blueprint мог изменить меш при создании.
    // Проверяем реальные размеры в координатах прохода:
    // так поворот прохода вокруг Z не мешает проверке границ.
    const FTransform& PassageTransform = Passage->GetActorTransform();
    // BuildingMesh is the root, so enforce the same world rotation as the preview.
    Barrier->SetActorRotation(FenceTransform.GetRotation());
    FBoxSphereBounds LocalBounds = Mesh->CalcBounds(
        Mesh->GetComponentTransform().GetRelativeTransform(PassageTransform));
    if (!LocalBounds.Origin.ContainsNaN() && !LocalBounds.BoxExtent.ContainsNaN())
    {
        const FVector AnchorOffset(LocalBounds.Origin.X, LocalBounds.Origin.Y,
            LocalBounds.Origin.Z - LocalBounds.BoxExtent.Z);
        Barrier->SetActorLocation(Barrier->GetActorLocation()
            - PassageTransform.TransformVector(AnchorOffset));
        LocalBounds = Mesh->CalcBounds(
            Mesh->GetComponentTransform().GetRelativeTransform(PassageTransform));
    }
    const FBoxSphereBounds WorldBounds =
        Mesh->CalcBounds(Mesh->GetComponentTransform());

    constexpr double Tolerance = 0.01;
    const bool bFitsPassage =
        !LocalBounds.Origin.ContainsNaN()
        && !LocalBounds.BoxExtent.ContainsNaN()
        && !WorldBounds.Origin.ContainsNaN()
        && !WorldBounds.BoxExtent.ContainsNaN()
        && LocalBounds.BoxExtent.X > 0.0
        && LocalBounds.BoxExtent.Y > 0.0
        && FMath::Abs(LocalBounds.Origin.X) <= Tolerance
        && FMath::Abs(LocalBounds.Origin.Y) <= Tolerance
        && FMath::Abs(LocalBounds.Origin.X) + LocalBounds.BoxExtent.X
        <= Passage->HalfSize.X + Tolerance
        && FMath::Abs(LocalBounds.Origin.Y) + LocalBounds.BoxExtent.Y
        <= Passage->HalfSize.Y + Tolerance
        && FMath::Abs(LocalBounds.Origin.Z - LocalBounds.BoxExtent.Z)
        <= Tolerance;

    if (!bFitsPassage || HasBuildingOverlap(Mesh, Mesh->GetComponentTransform(), Barrier))
    {
        Barrier->Destroy();
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: spawned mesh does not fit or overlaps another building."));
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierFit", "Преграда не помещается в выбранном проходе."));
    }

    // Сначала закрепляем преграду за проходом, затем оплачиваем.
    // Если оплата не прошла, уничтожение преграды снова откроет проход.
    if (!Passage->RegisterBarrier(Barrier))
    {
        Barrier->Destroy();
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: passage registration failed."));
        return RejectPlacement(NSLOCTEXT("Construction", "BarrierPassage", "Выберите свободный проход для преграды."));
    }

    if (!Money->TrySpend(Cost))
    {
        Barrier->Destroy();
        UE_LOG(LogTemp, Warning,
            TEXT("Barrier rejected: payment failed."));
        return RejectPlacement(NSLOCTEXT("Construction", "Rejected9", "Не удалось списать золото."));
    }

    UE_LOG(LogTemp, Log,
        TEXT("Barrier placed: %s. Passage: %s. Cost: %d. Balance: %d."),
        *Barrier->GetName(), *Passage->PassageId.ToString(),
        Cost, Money->CurrentMoney);

    RICSoundEffects::PlayAt(*Barrier, RICSoundEffects::EEffect::Construction);
    if (Cost > 0)
    {
        RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::PaymentForConstruction);
    }
    return true;
}

bool URICConstructionComponent::TryPlacePreview()
{
    if (bPreviewFrozen || !IsBuildingMode() || !SelectedBuildingClass)
    {
        return false;
    }
    if (SelectedType == ERICBuildingType::Barrier)
    {
        UpdateBarrierPreviewPosition();
        if (!TryPlaceBarrierAtPassage(SelectedPassage.Get(), SelectedBuildingClass))
        {
            return false;
        }
        CancelPreview();
        return true;
    }

    UpdatePreviewPosition();

    if (!bHasValidZonePosition)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: no valid zone position."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected0", "Здесь нельзя строить."));
    }
    const ARICBuilding* BuildingDefaults =
        SelectedBuildingClass.GetDefaultObject();

    URICMoneyComponent* Money = GetOwner()
        ? GetOwner()->FindComponentByClass<URICMoneyComponent>()
        : nullptr;

    if (!BuildingDefaults || !Money)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: missing building defaults or money component.")
        );

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected1", "Сооружение недоступно на этом уровне."));
    }

    const int32 Cost = BuildingDefaults->GetConstructionCost();

    if (!Money->CanAfford(Cost))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: cost %d, balance %d."),
            Cost,
            Money->CurrentMoney
        );

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected2", "Не хватает золота."));
    }

    UWorld* World = GetWorld();

    UStaticMeshComponent* PreviewMesh =
        PreviewActor->GetStaticMeshComponent();

    if (!World || !PreviewMesh || !PreviewMesh->GetStaticMesh())
    {
        return RejectPlacement(NSLOCTEXT("Construction", "Rejected3", "Модель сооружения недоступна."));
    }

    if (HasBuildingOverlap(PreviewMesh, PreviewMesh->GetComponentTransform()))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: overlaps another building."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected4", "Здесь уже стоит другое сооружение."));
    }

    const FTransform PlacementTransform =
        PreviewActor->GetActorTransform();

    FActorSpawnParameters SpawnParams;

    SpawnParams.Owner = GetOwner();

    // Позицию проверяет наша логика строительства.
    // Unreal не должен автоматически сдвигать здание.
    SpawnParams.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    ARICBuilding* NewBuilding = World->SpawnActor<ARICBuilding>(
        SelectedBuildingClass.Get(),
        PlacementTransform.GetLocation(),
        PlacementTransform.Rotator(),
        SpawnParams);

    if (!IsValid(NewBuilding)
        || NewBuilding->IsActorBeingDestroyed())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: could not spawn building."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected5", "Не удалось возвести сооружение."));
    }

    // Устанавливаем тот же масштаб и позицию, что были у превью.
    NewBuilding->SetActorTransform(PlacementTransform);

    UStaticMeshComponent* BuildingMesh =
        NewBuilding->BuildingMesh.Get();

    if (!BuildingMesh || !BuildingMesh->GetStaticMesh())
    {
        NewBuilding->Destroy();

        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: spawned building has no mesh."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected6", "Модель сооружения недоступна."));
    }

    // Повторно проверяем реальный объект:
    // Blueprint мог изменить его размеры при создании.
    const FBoxSphereBounds ActualBounds =
        BuildingMesh->CalcBounds(
            BuildingMesh->GetComponentTransform());

    if (ActualBounds.Origin.ContainsNaN()
        || ActualBounds.BoxExtent.ContainsNaN()
        || ActualBounds.BoxExtent.X <= 0.0
        || ActualBounds.BoxExtent.Y <= 0.0)
    {
        NewBuilding->Destroy();

        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: invalid building dimensions."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected7", "Размеры сооружения не позволяют его разместить."));
    }

    const FVector2D ActualHalfSize(
        ActualBounds.BoxExtent.X,
        ActualBounds.BoxExtent.Y);

    bool bInsideAllowedZone = false;

    for (TActorIterator<ARICBuildZone> It(World); It; ++It)
    {
        ARICBuildZone* Zone = *It;

        if (!Zone->IsBuildingAllowed(NewBuilding->BuildingType)
            || (!PreviewHighlightTarget.IsExplicitlyNull() && PreviewHighlightTarget.Get() != Zone))
        {
            continue;
        }

        const double BuildingBottom =
            ActualBounds.Origin.Z - ActualBounds.BoxExtent.Z;

        if (FMath::Abs(
            BuildingBottom - Zone->GetActorLocation().Z) > 0.01)
        {
            continue;
        }

        FVector NearestCenter;

        if (!FindPositionInZone(
            *Zone,
            ActualHalfSize,
            ActualBounds.Origin,
            NearestCenter))
        {
            continue;
        }

        const double DX =
            NearestCenter.X - ActualBounds.Origin.X;

        const double DY =
            NearestCenter.Y - ActualBounds.Origin.Y;

        if (DX * DX + DY * DY <= 0.0001)
        {
            bInsideAllowedZone = true;
            break;
        }
    }

    if (!bInsideAllowedZone
        || HasBuildingOverlap(BuildingMesh, BuildingMesh->GetComponentTransform(), NewBuilding))
    {
        NewBuilding->Destroy();

        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: spawned building does not fit."));

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected8", "Сооружение не помещается в выбранном месте."));
    }
    if (!Money->TrySpend(Cost))
    {
        NewBuilding->Destroy();

        UE_LOG(
            LogTemp,
            Warning,
            TEXT("Construction rejected: payment failed.")
        );

        return RejectPlacement(NSLOCTEXT("Construction", "Rejected9", "Не удалось списать золото."));
    }
    UE_LOG(
        LogTemp,
        Log,
        TEXT("Building placed: %s"),
        *NewBuilding->GetName());

    RICSoundEffects::PlayAt(*NewBuilding, RICSoundEffects::EEffect::Construction);
    if (Cost > 0)
    {
        RICSoundEffects::PlayUI(this, RICSoundEffects::EEffect::PaymentForConstruction);
    }
    CancelPreview();

    return true;
}
bool URICConstructionComponent::GetBarrierPlacementTransform(
    const ARICPassage& Passage,
    TSubclassOf<ARICBuilding> BuildingClass,
    FTransform& OutTransform) const
{
    const UStaticMeshComponent* Mesh = GetBuildingMesh(BuildingClass);
    if (!Mesh || !Mesh->GetStaticMesh())
    {
        return false;
    }
    const FVector Scale = Mesh->GetRelativeScale3D();
    return GetBarrierTransform(Passage, *Mesh, Scale, GetMeshBoundsAtScale(*Mesh, Scale), OutTransform);
}

bool URICConstructionComponent::GetBarrierTransform(
    const ARICPassage& Passage,
    const UStaticMeshComponent& Mesh,
    const FVector& Scale,
    const FBoxSphereBounds& Bounds,
    FTransform& OutTransform) const
{
    if (Passage.IsActorBeingDestroyed() || !Passage.IsOpen())
    {
        return false;
    }

    // Размер прохода задаём через HalfSize.
    // Разрешён только поворот вокруг вертикальной оси.
    if (!Passage.GetActorScale3D().Equals(
        FVector::OneVector, 0.0001)
        || !Passage.GetActorUpVector().Equals(
            FVector::UpVector, 0.0001))
    {
        return false;
    }

    if (Bounds.BoxExtent.ContainsNaN() || Passage.HalfSize.ContainsNaN()
        || Bounds.BoxExtent.X <= 0.0 || Bounds.BoxExtent.Y <= 0.0
        || Passage.HalfSize.X <= 0.0 || Passage.HalfSize.Y <= 0.0)
    {
        return false;
    }

    // Fit the footprint to this passage while keeping the fence height.
    const double Fit = FMath::Min3(1.0,
        Passage.HalfSize.X * 0.99 / Bounds.BoxExtent.X,
        Passage.HalfSize.Y * 0.99 / Bounds.BoxExtent.Y);
    const FVector FittedScale = Scale * FVector(Fit, Fit, 1.0);
    const FBoxSphereBounds FittedBounds = GetMeshBoundsAtScale(Mesh, FittedScale);

    const FRotator Rotation(
        0.0,
        Passage.GetActorRotation().Yaw,
        0.0);

    // Смещение центра меша тоже поворачиваем вместе с преградой.
    const FVector RotatedOffset = Rotation.RotateVector(
        FVector(FittedBounds.Origin.X, FittedBounds.Origin.Y, 0.0));

    FVector Location = Passage.GetActorLocation() - RotatedOffset;
    Location.Z = Passage.GetActorLocation().Z + (FittedBounds.BoxExtent.Z - FittedBounds.Origin.Z);

    OutTransform = FTransform(Rotation, Location, FittedScale);
    return !HasBuildingOverlap(&Mesh, GetBarrierMeshTransform(Mesh, OutTransform));
}
void URICConstructionComponent::UpdateBarrierPreviewPosition()
{
    bHasValidZonePosition = false;
    SelectedPassage.Reset();

    UWorld* World = GetWorld();
    APlayerController* Controller =
        Cast<APlayerController>(GetOwner());

    if (!World || !Controller || !IsValid(PreviewActor.Get()))
    {
        HidePassageHighlights();

        if (IsValid(PreviewActor.Get()))
        {
            PreviewActor->SetActorHiddenInGame(true);
        }

        return;
    }

    FVector RayOrigin = FVector::ZeroVector;
    FVector RayDirection = FVector::ZeroVector;

    const bool bHasMouseRay =
        Controller->DeprojectMousePositionToWorld(
            RayOrigin, RayDirection)
        && FMath::Abs(RayDirection.Z) > 0.000001;

    double BestDistanceSquared = 1.e30;
    ARICPassage* CandidatePassage = nullptr;

    for (TActorIterator<ARICPassage> It(World); It; ++It)
    {
        ARICPassage* Passage = *It;
        const bool bEligible =
            (PreviewHighlightTarget.IsExplicitlyNull() || PreviewHighlightTarget.Get() == Passage)
            && Passage->IsOpen();

        Passage->SetHighlighted(bEligible);

        if (!bEligible || !bHasMouseRay)
        {
            continue;
        }

        const double DistanceAlongRay =
            (Passage->GetActorLocation().Z - RayOrigin.Z)
            / RayDirection.Z;

        if (DistanceAlongRay < 0.0)
        {
            continue;
        }

        const FVector CursorOnPlane =
            RayOrigin + RayDirection * DistanceAlongRay;

        const FVector LocalCursor =
            Passage->GetActorTransform().InverseTransformPosition(
                CursorOnPlane);

        // Выбираем проход, только когда курсор внутри его площади.
        if (FMath::Abs(LocalCursor.X) > Passage->HalfSize.X
            || FMath::Abs(LocalCursor.Y) > Passage->HalfSize.Y)
        {
            continue;
        }

        const double DistanceSquared =
            LocalCursor.X * LocalCursor.X
            + LocalCursor.Y * LocalCursor.Y;

        if (DistanceSquared < BestDistanceSquared)
        {
            BestDistanceSquared = DistanceSquared;
            CandidatePassage = Passage;
        }
    }

    FTransform PlacementTransform;
    if (IsValid(CandidatePassage)
        && GetBarrierPlacementTransform(*CandidatePassage, SelectedBuildingClass, PlacementTransform))
    {
        SelectedPassage = CandidatePassage;
        bHasValidZonePosition = true;
        if (const UStaticMeshComponent* Mesh = GetBuildingMesh(SelectedBuildingClass))
        {
            PreviewActor->SetActorTransform(GetBarrierMeshTransform(*Mesh, PlacementTransform));
        }
    }

    PreviewActor->SetActorHiddenInGame(!bHasValidZonePosition);
}
void URICConstructionComponent::HidePassageHighlights()
{
    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    for (TActorIterator<ARICPassage> It(World); It; ++It)
    {
        It->SetHighlighted(false);
    }
}
