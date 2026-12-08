#include "UI/RICTimeOfDayWidget.h"

#include "Components/Image.h"
#include "EngineUtils.h"
#include "Lighting/DayNightManager.h"

void URICTimeOfDayWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (TActorIterator<ADayNightManager> Manager(GetWorld()); Manager)
    {
        Lighting = *Manager;
        NightBlend = Manager->GetDarknessProgress();
    }
    static const FName Names[] = { TEXT("DaySky"), TEXT("NightSky"), TEXT("Sun"), TEXT("Moon"), TEXT("SunsetSky") };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
    {
        auto* Image = Cast<UImage>(GetWidgetFromName(Names[Index]));
        SkyImages[Index] = Image;
        if (Image)
        {
            Image->SetRenderTranslation(FVector2D::ZeroVector);
            FLinearColor Tint = Image->GetColorAndOpacity();
            Tint.A = 1.0f;
            Image->SetColorAndOpacity(Tint);
        }
    }
    ApplyImageBlend();
}

void URICTimeOfDayWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
    Super::NativeTick(Geometry, DeltaTime);
    if (const ADayNightManager* Manager = Lighting.Get())
    {
        const float Darkness = Manager->GetDarknessProgress();
        if (NightBlend != Darkness)
        {
            NightBlend = Darkness;
            ApplyImageBlend();
        }
    }
}

void URICTimeOfDayWidget::ApplyImageBlend()
{
    const float DayAlpha = FMath::Max(0.0f, 1.0f - 2.0f * NightBlend);
    const float NightAlpha = FMath::Max(0.0f, 2.0f * NightBlend - 1.0f);
    const float Opacity[] = { DayAlpha, NightAlpha, 1.0f - NightBlend, NightBlend, 1.0f - DayAlpha - NightAlpha };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Opacity); ++Index)
    {
        if (auto* Image = SkyImages[Index].Get())
        {
            const float Alpha = Opacity[Index];
            const ESlateVisibility ImageVisibility = Alpha > 0.0f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden;
            if (Image->GetRenderOpacity() != Alpha) Image->SetRenderOpacity(Alpha);
            if (Image->GetVisibility() != ImageVisibility) Image->SetVisibility(ImageVisibility);
        }
    }
}
