#include "Editor/RICTrainingAnimationsCommandlet.h"

#if WITH_EDITOR
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/WidgetAnimation.h"
#include "Components/Image.h"
#include "MovieScene.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/SavePackage.h"
#include "Engine/Texture2D.h"
#include "AssetRegistry/AssetRegistryModule.h"
#endif

#if WITH_EDITOR
static UTexture2D* MakeTrainingArrowTexture(bool bRight)
{
    const FString Name = bRight ? TEXT("TrainingRightArrow") : TEXT("TrainingLeftArrow");
    const FString Path = TEXT("/Game/UI/") + Name;
    if (UTexture2D* Existing = LoadObject<UTexture2D>(nullptr, *(Path + TEXT(".") + Name)))
        return Existing;
    UPackage* Package = CreatePackage(*Path);
    auto* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
    constexpr int32 Size = 128;
    TArray<FColor> Pixels;
    Pixels.SetNumUninitialized(Size * Size);
    for (int32 Y = 0; Y < Size; ++Y)
    {
        for (int32 X = 0; X < Size; ++X)
        {
            const int32 U = bRight ? X : Size - 1 - X;
            const int32 D = FMath::Abs(Y - Size / 2);
            const bool bArrow = (U >= 27 && U <= 72 && D <= 9)
                || (U >= 64 && U <= 103 && D <= (103 - U) * 0.85f);
            const int32 Edge = FMath::Min(FMath::Min(X, Y), FMath::Min(Size - 1 - X, Size - 1 - Y));
            Pixels[Y * Size + X] = bArrow || Edge < 5 ? FColor(35, 25, 16)
                : FColor(218 - Y / 5, 166 - Y / 5, 99 - Y / 6);
        }
    }
    Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
    Texture->CompressionSettings = TC_EditorIcon;
    Texture->MipGenSettings = TMGS_NoMipmaps;
    Texture->UpdateResource();
    FAssetRegistryModule::AssetCreated(Texture);
    Package->MarkPackageDirty();
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    const FString Filename = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
    return UPackage::SavePackage(Package, Texture, *Filename, Args) ? Texture : nullptr;
}
#endif

int32 URICTrainingAnimationsCommandlet::Main(const FString& Params)
{
#if WITH_EDITOR
    UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/UI/WBP_Training.WBP_Training"));
    if (!Blueprint || !Blueprint->WidgetTree) return 1;
    UWidget* Left = Blueprint->WidgetTree->FindWidget(TEXT("LeftArrow"));
    UWidget* Right = Blueprint->WidgetTree->FindWidget(TEXT("RightArrow"));
    if (!Cast<UImage>(Left) || !Cast<UImage>(Right)) return 2;

    Blueprint->Modify();
    UTexture2D* LeftTexture = MakeTrainingArrowTexture(false);
    UTexture2D* RightTexture = MakeTrainingArrowTexture(true);
    if (!LeftTexture || !RightTexture) return 6;
    CastChecked<UImage>(Left)->SetBrushFromTexture(LeftTexture);
    CastChecked<UImage>(Right)->SetBrushFromTexture(RightTexture);
    for (UWidget* Arrow : {Left, Right})
    {
        const FString Side = Arrow == Left ? TEXT("LeftArrow") : TEXT("RightArrow");
        for (const FString& Effect : {FString(TEXT("On")), FString(TEXT("Off")), FString(TEXT("Click"))})
        {
            const FString Name = Effect + Side;
            if (Blueprint->Animations.ContainsByPredicate([&Name](const UWidgetAnimation* Existing)
                { return Existing && Existing->GetDisplayLabel() == Name; })) continue;

            UWidgetAnimation* Animation = NewObject<UWidgetAnimation>(Blueprint, FName(*Name), RF_Transactional);
            Animation->SetDisplayLabel(Name);
            Animation->MovieScene = NewObject<UMovieScene>(Animation, FName(*Name), RF_Transactional);
            UMovieScene* Scene = Animation->MovieScene;
            Scene->SetDisplayRate(FFrameRate(30, 1));
            const FFrameRate Rate = Scene->GetTickResolution();
            const bool bClick = Effect == TEXT("Click");
            const int32 End = FMath::Max(2, FMath::RoundToInt(Rate.AsDecimal() * (bClick ? 0.18 : 0.25)));
            Scene->SetPlaybackRange(FFrameNumber(0), End + 1);
#if WITH_EDITORONLY_DATA
            Scene->GetEditorData().WorkStart = 0.0;
            Scene->GetEditorData().WorkEnd = double(End) / Rate.AsDecimal();
#endif
            const FGuid Id = Scene->AddPossessable(Arrow->GetName(), Arrow->GetClass());
            FWidgetAnimationBinding Binding;
            Binding.WidgetName = Arrow->GetFName();
            Binding.AnimationGuid = Id;
            Animation->AnimationBindings.Add(Binding);
            UMovieSceneFloatTrack* Track = Scene->AddTrack<UMovieSceneFloatTrack>(Id);
            if (!Track) return 3;
            Track->SetPropertyNameAndPath(TEXT("RenderOpacity"), TEXT("RenderOpacity"));
            auto* Section = Cast<UMovieSceneFloatSection>(Track->CreateNewSection());
            if (!Section) return 4;
            Track->AddSection(*Section);
            Section->SetRange(TRange<FFrameNumber>(0, End + 1));
            auto& Channel = Section->GetChannel();
            const float Start = Effect == TEXT("On") ? 0.f : 1.f;
            const float Finish = Effect == TEXT("Off") ? 0.f : 1.f;
            Channel.AddLinearKey(FFrameNumber(0), Start);
            if (bClick) Channel.AddLinearKey(FFrameNumber(End / 2), 0.35f);
            Channel.AddLinearKey(FFrameNumber(End), Finish);
            Blueprint->Animations.Add(Animation);
            Blueprint->WidgetVariableNameToGuidMap.Add(Animation->GetFName(), FGuid::NewGuid());
        }
    }
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    UPackage* Package = Blueprint->GetOutermost();
    Package->MarkPackageDirty();
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
    return UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs) ? 0 : 5;
#else
    return 1;
#endif
}
