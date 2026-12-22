#include "RICPassage.h"

#include "RICBuilding.h"
#include "Components/BoxComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

ARICPassage::ARICPassage()
{
	PrimaryActorTick.bCanEverTick = false;

	PassageBounds = CreateDefaultSubobject<UBoxComponent>(
		TEXT("PassageBounds")
	);

	SetRootComponent(PassageBounds);

	PassageBounds->SetBoxExtent(HalfSize);
	PassageBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PassageBounds->SetGenerateOverlapEvents(false);
	PassageBounds->SetCanEverAffectNavigation(false);
	PassageBounds->SetHiddenInGame(true);

	DirectionArrow = CreateDefaultSubobject<UArrowComponent>(
		TEXT("DirectionArrow")
	);

	DirectionArrow->SetupAttachment(PassageBounds);
	DirectionArrow->SetHiddenInGame(true);

	HighlightMesh = CreateDefaultSubobject<UStaticMeshComponent>(
		TEXT("HighlightMesh")
	);

	HighlightMesh->SetupAttachment(PassageBounds);
	HighlightMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HighlightMesh->SetGenerateOverlapEvents(false);
	HighlightMesh->SetCanEverAffectNavigation(false);
	HighlightMesh->SetCastShadow(false);
	HighlightMesh->SetVisibility(false);
	HighlightMesh->SetHiddenInGame(true);

	GroundHighlight = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("GroundHighlight"));
	GroundHighlight->SetupAttachment(PassageBounds);
	GroundHighlight->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GroundHighlight->SetGenerateOverlapEvents(false);
	GroundHighlight->SetCanEverAffectNavigation(false);
	GroundHighlight->SetCastShadow(false);
	GroundHighlight->SetVisibility(false);
	GroundHighlight->SetHiddenInGame(true);
}

void ARICPassage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (HalfSize.ContainsNaN())
	{
		HalfSize = FVector(100.0f, 150.0f, 100.0f);
	}

	HalfSize.X = FMath::Max(1.0f, HalfSize.X);
	HalfSize.Y = FMath::Max(1.0f, HalfSize.Y);
	HalfSize.Z = FMath::Max(1.0f, HalfSize.Z);

	RingId = FMath::Max(0, RingId);

	PassageBounds->SetBoxExtent(HalfSize);

	bHighlightFootprintResolved = false;
	bHasGroundHighlight = false;
	GroundHighlight->ClearAllMeshSections();
	FitFallbackHighlight();

	HighlightMesh->SetMaterial(0, HighlightMaterial.Get());

	RefreshHighlight();
}

void ARICPassage::BeginPlay()
{
	Super::BeginPlay();
	FitFallbackHighlight();
	// Проверка в редакторе не должна оставлять подсветку включённой в игре.
	SetHighlighted(false);
	PassageId = FGuid::NewGuid();

	UE_LOG(
		LogTemp,
		Log,
		TEXT("Passage initialized: %s. ID: %s. Ring: %d. Open: %s"),
		*GetName(),
		*PassageId.ToString(),
		RingId,
		IsOpen() ? TEXT("Yes") : TEXT("No")
	);
}

void ARICPassage::FitFallbackHighlight()
{
	const UStaticMesh* Plane = HighlightMesh->GetStaticMesh();
	if (!Plane) return;

	const FBoxSphereBounds Bounds = Plane->GetBounds();
	if (Bounds.BoxExtent.X <= UE_SMALL_NUMBER || Bounds.BoxExtent.Y <= UE_SMALL_NUMBER) return;

	// Keep the visual footprint consistent across passages.
	constexpr double HighlightHalfWidth = 115.0;
	constexpr double HighlightHalfDepth = 65.0;
	const FVector Scale(
		HighlightHalfWidth / Bounds.BoxExtent.X, HighlightHalfDepth / Bounds.BoxExtent.Y, 1.0);
	HighlightMesh->SetRelativeRotation(FRotator::ZeroRotator);
	HighlightMesh->SetRelativeScale3D(Scale);
	HighlightMesh->SetRelativeLocation(FVector(0.0, 0.0, 2.0) - Bounds.Origin * Scale);
}

bool ARICPassage::BuildGroundHighlight()
{
	UWorld* World = GetWorld();
	if (!World || !HighlightMaterial) return false;

	const FTransform Transform = GetActorTransform();
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(PassageHighlight), true, this);
	constexpr double Clearance = 2.0;
	constexpr double RaisedEdgeHeight = 8.0;
	constexpr double AcrossStep = 12.0;
	constexpr double AlongStep = 8.0;
	constexpr double HighlightHalfWidth = 115.0;
	constexpr double HighlightHalfDepth = 65.0;
	const double MaxWidth = FMath::Max(HalfSize.X + 60.0, 230.0);
	const double MaxDepth = FMath::Max(HalfSize.Y + 45.0, 165.0);

	auto GroundAt = [&](double X, double Y, double& OutHeight)
	{
		FHitResult Hit;
		const FVector Start = Transform.TransformPosition(FVector(X, Y, 65.0));
		const FVector End = Transform.TransformPosition(FVector(X, Y, -65.0));
		if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query)) return false;
		OutHeight = Transform.InverseTransformPosition(Hit.ImpactPoint).Z;
		return true;
	};

	auto FindRow = [&](double Y, FVector& Left, FVector& Right)
	{
		double CenterHeight;
		if (!GroundAt(0.0, Y, CenterHeight) || FMath::Abs(CenterHeight) > RaisedEdgeHeight) return false;

		auto FindEdge = [&](double Direction, FVector& Edge)
		{
			double Height;
			for (double Distance = AcrossStep; Distance <= MaxWidth; Distance += AcrossStep)
			{
				if (!GroundAt(Direction * Distance, Y, Height)) return false;
				if (Height < CenterHeight + RaisedEdgeHeight) continue;

				double Inside = Distance - AcrossStep;
				double Outside = Distance;
				for (int32 Index = 0; Index < 4; ++Index)
				{
					const double Midpoint = (Inside + Outside) * 0.5;
					if (!GroundAt(Direction * Midpoint, Y, Height) || Height >= CenterHeight + RaisedEdgeHeight)
						Outside = Midpoint;
					else
						Inside = Midpoint;
				}
			const double X = Direction * FMath::Min(HighlightHalfWidth, FMath::Max(0.0, Inside - Clearance));
				if (!GroundAt(X, Y, Height)) return false;
				Edge = FVector(X, Y, Height + Clearance);
				return true;
			}
			return false;
		};

		// A row belongs to the passage only while raised edges enclose it on both sides.
		return FindEdge(-1.0, Left) && FindEdge(1.0, Right);
	};

	FVector Left, Right;
	if (!FindRow(0.0, Left, Right)) return false;
	TArray<FVector> Rows[] = {{Left, Right}, {}};
	for (int32 Side = 0; Side < UE_ARRAY_COUNT(Rows); ++Side)
	{
		const double Direction = Side == 0 ? 1.0 : -1.0;
		for (double Depth = AlongStep; Depth <= HighlightHalfDepth; Depth += AlongStep)
		{
			if (!FindRow(Direction * Depth, Left, Right)) break;
			Rows[Side].Add(Left);
			Rows[Side].Add(Right);
		}
	}

	TArray<FVector> Vertices;
	for (int32 Index = Rows[1].Num() - 2; Index >= 0; Index -= 2)
	{
		Vertices.Add(Rows[1][Index]);
		Vertices.Add(Rows[1][Index + 1]);
	}
	Vertices.Append(Rows[0]);
	if (Vertices.Num() < 4) return false;

	TArray<int32> Triangles;
	for (int32 Index = 0; Index + 3 < Vertices.Num(); Index += 2)
	{
		Triangles.Append({Index, Index + 1, Index + 3, Index, Index + 3, Index + 2});
	}
	TArray<FVector2D> UVs;
	for (const FVector& Vertex : Vertices)
	{
		UVs.Emplace(0.5 + Vertex.X / (2.0 * MaxWidth), 0.5 + Vertex.Y / (2.0 * MaxDepth));
	}
	TArray<FVector> Normals;
	Normals.Init(FVector::UpVector, Vertices.Num());
	GroundHighlight->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, {}, {}, {}, {}, {}, false, false);
	GroundHighlight->SetMaterial(0, HighlightMaterial.Get());
	return true;
}

bool ARICPassage::IsOpen() const
{
	return GetInstalledBarrier() == nullptr;
}

bool ARICPassage::RegisterBarrier(ARICBuilding* Barrier)
{
	if (!IsOpen() ||
		!IsValid(Barrier) ||
		Barrier->IsActorBeingDestroyed() ||
		Barrier->BuildingType != ERICBuildingType::Barrier)
	{
		return false;
	}

	// Убираем предыдущую подписку, если ссылка ещё существует.
	if (IsValid(InstalledBarrier.Get()))
	{
		InstalledBarrier->OnDestroyed.RemoveDynamic(
			this,
			&ARICPassage::OnBarrierDestroyed
		);
	}

	InstalledBarrier = Barrier;

	InstalledBarrier->OnDestroyed.AddDynamic(
		this,
		&ARICPassage::OnBarrierDestroyed
	);
	RefreshHighlight();
	UE_LOG(
		LogTemp,
		Log,
		TEXT("Passage closed: %s. Barrier: %s"),
		*PassageId.ToString(),
		*Barrier->GetName()
	);

	return true;
}

void ARICPassage::OnBarrierDestroyed(AActor* DestroyedActor)
{
	if (DestroyedActor != InstalledBarrier.Get())
	{
		return;
	}

	InstalledBarrier = nullptr;
	RefreshHighlight();
	UE_LOG(
		LogTemp,
		Log,
		TEXT("Passage reopened: %s"),
		*PassageId.ToString()
	);
}

void ARICPassage::EndPlay(
	const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(InstalledBarrier.Get()))
	{
		InstalledBarrier->OnDestroyed.RemoveDynamic(
			this,
			&ARICPassage::OnBarrierDestroyed
		);
	}

	InstalledBarrier = nullptr;

	Super::EndPlay(EndPlayReason);
}
void ARICPassage::SetHighlighted(bool bEnabled)
{
	bHighlightRequested = bEnabled;
	RefreshHighlight();
}

void ARICPassage::RefreshHighlight()
{
	if (!HighlightMesh)
	{
		return;
	}

	const bool bShow = bHighlightRequested && IsOpen();
	if (bShow && HasActorBegunPlay() && !bHighlightFootprintResolved)
	{
		bHasGroundHighlight = BuildGroundHighlight();
		bHighlightFootprintResolved = true;
	}
	const bool bShowGround = bShow && bHasGroundHighlight;
	const bool bShowFallback = bShow && !bHasGroundHighlight;
	GroundHighlight->SetVisibility(bShowGround);
	GroundHighlight->SetHiddenInGame(!bShowGround);
	HighlightMesh->SetVisibility(bShowFallback);
	HighlightMesh->SetHiddenInGame(!bShowFallback);
}

void ARICPassage::ShowHighlight()
{
	SetHighlighted(true);
}

void ARICPassage::HideHighlight()
{
	SetHighlighted(false);
}

ARICBuilding* ARICPassage::GetInstalledBarrier() const
{
	ARICBuilding* Barrier = InstalledBarrier.Get();
	return IsValid(Barrier) && !Barrier->IsActorBeingDestroyed()
		? Barrier : nullptr;
}

FRICPassageData ARICPassage::GetPassageData() const
{
	FRICPassageData Data;
	Data.Passage = const_cast<ARICPassage*>(this);
	Data.PassageId = PassageId;
	Data.RingId = RingId;
	Data.PassageLocation = GetActorLocation();

	ARICBuilding* Barrier = GetInstalledBarrier();
	Data.bIsOpen = (Barrier == nullptr);
	if (Barrier)
	{
		Data.Barrier = Barrier;
		Data.BarrierId = Barrier->BuildingId;
		Data.BarrierLocation = Barrier->GetActorLocation();
		Data.BarrierHP = Barrier->CurrentHP;
		Data.BarrierMaxHP = Barrier->MaxHP;
	}
	return Data;
}
