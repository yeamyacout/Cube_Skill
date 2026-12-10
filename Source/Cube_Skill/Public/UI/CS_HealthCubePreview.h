#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_HealthCubePreview.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UStaticMeshComponent;
class UPointLightComponent;
class USceneComponent;
class ACS_PlayerCharacter;

/**
 * 血条末端的方块
 *
 * 网格从玩家手上的 Cube 抄过来，直接画在主画面里，
 * 每帧贴到血条细线右端的屏幕位置上。
 * 朝向是手上的翻转，再叠一层沿血线滚动的旋转。
 */
UCLASS()
class CUBE_SKILL_API ACS_HealthCubePreview : public AActor
{
	GENERATED_BODY()

public:
	ACS_HealthCubePreview();

	/** 创建渲染目标并让相机只拍这个 Actor */
	void InitializeCapture();

	/** 按玩家手上的 Cube 重建网格。已经建过就只更新颜色 */
	void AdoptHeldCube(ACS_PlayerCharacter* Player);

	/**
	 * 先挂到玩家摄像机前方，避免对齐血条失败时方块留在场景外
	 */
	void EnsureOnCamera(USceneComponent* Camera, const FQuat& HandWorldRotation);

	/**
	 * 挂到手上 Cube 的同一个父组件上，之后跟着玩家的视角走，不用每帧重算屏幕位置
	 */
	void AttachForView(USceneComponent* Parent);

	/** 血量为 0 和满血时，方块在父组件局部空间里的位置。窗口尺寸变了再重锁。 */
	void LockEndpoints(const FVector& LocalAtEmpty, const FVector& LocalAtFull, float UniformScale);

	void UnlockView() { bViewLocked = false; }

	bool IsViewLocked() const { return bViewLocked; }

	float GetSubjectSize() const { return SubjectSize; }

	/** 按当前血量把方块放到细线右端，并写上翻转和滚动。血量没在变时不要每帧调用。 */
	void SetViewPose(float Percent, const FQuat& HandWorldRotation, float RollDegrees);

	/**
	 * 手上的翻转姿态再叠加滚动角
	 *
	 * RollDegrees 绕相机朝前的轴，画面上就是贴着血线滚。血线往右走和往左走方向相反。
	 */
	void SetCubeOrientation(const FQuat& HandRotation, float RollDegrees);

	void SetGlowColor(const FLinearColor& Color, FName ParamName);

	UTextureRenderTarget2D* GetRenderTarget() const { return RenderTarget; }

	/** 手上的网格已经抄过来，可以拍进血条 */
	bool IsReady() const { return bAdopted; }

	/**
	 * 把源网格的显隐抄过来（未解锁的宝石保持隐藏）
	 *
	 * 丢出方块时整棵展示网格都会被藏起来，那种情况不跟，血条上的方块继续留着。
	 */
	void SyncSourceVisibility();

	/** 姿态或颜色变了才重拍，避免血条静止时每帧都捕获 */
	void CaptureIfDirty();

protected:
	virtual void BeginPlay() override;

private:
	void CopyStaticMeshes(USceneComponent* DisplayRoot, USceneComponent* Source);
	void FrameSubject();
	void ApplyLightingChannels(UPrimitiveComponent* Primitive) const;
	void SetupPreviewLight(UPointLightComponent* Light, const FRotator& Aim, float Intensity) const;

	UPROPERTY()
	TObjectPtr<USceneComponent> PreviewPivot;

	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> KeyLight;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> FillLight;

	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> CopiedMeshes;

	TWeakObjectPtr<USceneComponent> SourceRoot;

	TArray<TWeakObjectPtr<UStaticMeshComponent>> SourceMeshes;

	FName GlowParamName = TEXT("GlowColor");
	bool bAdopted = false;
	bool bCaptureDirty = true;

	/** 抄过来的模型最长边，用来把方块缩成屏幕上的那一格 */
	float SubjectSize = 100.f;

	bool bViewLocked = false;
	FVector LocalAtEmpty = FVector::ZeroVector;
	FVector LocalAtFull = FVector::ZeroVector;
};
