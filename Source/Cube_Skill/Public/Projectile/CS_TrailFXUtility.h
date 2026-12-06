// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class UNiagaraSystem;

/**
 * 轨迹/标记特效的通用判定
 */
namespace CS_TrailFXUtility
{
	/**
	 * 判断一个 Niagara 系统是否依赖【样条数据接口】来决定粒子位置
	 *
	 * 为什么需要这个判断：
	 * 这类系统（如 NS_Spline_*）的粒子位置全部来自
	 * SampleSplinePositionByUnitDistanceWS，而该函数在拿不到样条组件时
	 * 直接返回 FVector::ZeroVector（见引擎 NiagaraDataInterfaceSpline.cpp），
	 * 也就是说粒子会全部堆在【世界原点】，而不是组件的摆放位置。
	 *
	 * 样条组件的取用顺序（引擎 PerInstanceTick）：
	 *   1. User 参数绑定的样条（本项目这些系统没有暴露，改不了）
	 *   2. SoftSourceActor
	 *   3. 组件所属 Actor 上第一个 USplineComponent  ← 唯一能用的途径
	 *
	 * 结论：这类系统只能由【自带 SplineComponent 的蓝图 Actor】承载，
	 * 用 SpawnSystemAtLocation/SpawnSystemAttached 直接生成必然跑到世界原点。
	 */
	bool IsSplineDependent(const UNiagaraSystem* System);
}
