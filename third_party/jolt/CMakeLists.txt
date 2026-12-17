# Builds JoltPhysics v5.7.0 (MIT) from third_party/jolt as a static library `jolt` (PHY-11).
set(JOLT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

set(JOLT_SOURCES
	"${JOLT_DIR}/Jolt/AABBTree/AABBTreeBuilder.cpp"
	"${JOLT_DIR}/Jolt/Compute/ComputeSystem.cpp"
	"${JOLT_DIR}/Jolt/Core/Color.cpp"
	"${JOLT_DIR}/Jolt/Core/Factory.cpp"
	"${JOLT_DIR}/Jolt/Core/IssueReporting.cpp"
	"${JOLT_DIR}/Jolt/Core/JobSystemSingleThreaded.cpp"
	"${JOLT_DIR}/Jolt/Core/JobSystemThreadPool.cpp"
	"${JOLT_DIR}/Jolt/Core/JobSystemWithBarrier.cpp"
	"${JOLT_DIR}/Jolt/Core/LinearCurve.cpp"
	"${JOLT_DIR}/Jolt/Core/Memory.cpp"
	"${JOLT_DIR}/Jolt/Core/Profiler.cpp"
	"${JOLT_DIR}/Jolt/Core/RTTI.cpp"
	"${JOLT_DIR}/Jolt/Core/Semaphore.cpp"
	"${JOLT_DIR}/Jolt/Core/StringTools.cpp"
	"${JOLT_DIR}/Jolt/Core/TickCounter.cpp"
	"${JOLT_DIR}/Jolt/Geometry/ConvexHullBuilder.cpp"
	"${JOLT_DIR}/Jolt/Geometry/ConvexHullBuilder2D.cpp"
	"${JOLT_DIR}/Jolt/Geometry/Indexify.cpp"
	"${JOLT_DIR}/Jolt/Geometry/OrientedBox.cpp"
	"${JOLT_DIR}/Jolt/Math/Vec3.cpp"
	"${JOLT_DIR}/Jolt/ObjectStream/SerializableObject.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/Body.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/BodyCreationSettings.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/BodyInterface.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/BodyManager.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/MassProperties.cpp"
	"${JOLT_DIR}/Jolt/Physics/Body/MotionProperties.cpp"
	"${JOLT_DIR}/Jolt/Physics/Character/Character.cpp"
	"${JOLT_DIR}/Jolt/Physics/Character/CharacterBase.cpp"
	"${JOLT_DIR}/Jolt/Physics/Character/CharacterVirtual.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/BroadPhase/BroadPhase.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/BroadPhase/BroadPhaseBruteForce.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/BroadPhase/BroadPhaseQuadTree.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/BroadPhase/QuadTree.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CastConvexVsTriangles.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CastSphereVsTriangles.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CollideConvexVsTriangles.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CollideSphereVsTriangles.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CollisionDispatch.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/CollisionGroup.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/EstimateCollisionResponse.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/GroupFilter.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/GroupFilterTable.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/ManifoldBetweenTwoFaces.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/NarrowPhaseQuery.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/NarrowPhaseStats.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/PhysicsMaterial.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/PhysicsMaterialSimple.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/BoxShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/CapsuleShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/CompoundShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/ConvexHullShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/ConvexShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/CylinderShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/DecoratedShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/EmptyShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/HeightFieldShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/MeshShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/MutableCompoundShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/PlaneShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/RotatedTranslatedShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/ScaledShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/Shape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/SphereShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/StaticCompoundShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/TaperedCapsuleShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/TaperedCylinderShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/Shape/TriangleShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Collision/TransformedShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/ConeConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/Constraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/ConstraintManager.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/ContactConstraintManager.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/DistanceConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/FixedConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/GearConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/HingeConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/MotorSettings.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/PathConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/PathConstraintPath.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/PathConstraintPathHermite.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/PointConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/PulleyConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/RackAndPinionConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/SixDOFConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/SliderConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/SpringSettings.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/SwingTwistConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Constraints/TwoBodyConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/DeterminismLog.cpp"
	"${JOLT_DIR}/Jolt/Physics/IslandBuilder.cpp"
	"${JOLT_DIR}/Jolt/Physics/LargeIslandSplitter.cpp"
	"${JOLT_DIR}/Jolt/Physics/PhysicsScene.cpp"
	"${JOLT_DIR}/Jolt/Physics/PhysicsSystem.cpp"
	"${JOLT_DIR}/Jolt/Physics/PhysicsUpdateContext.cpp"
	"${JOLT_DIR}/Jolt/Physics/Ragdoll/Ragdoll.cpp"
	"${JOLT_DIR}/Jolt/Physics/SoftBody/SoftBodyCreationSettings.cpp"
	"${JOLT_DIR}/Jolt/Physics/SoftBody/SoftBodyMotionProperties.cpp"
	"${JOLT_DIR}/Jolt/Physics/SoftBody/SoftBodyShape.cpp"
	"${JOLT_DIR}/Jolt/Physics/SoftBody/SoftBodySharedSettings.cpp"
	"${JOLT_DIR}/Jolt/Physics/StateRecorderImpl.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/MotorcycleController.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/TrackedVehicleController.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleAntiRollBar.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleCollisionTester.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleConstraint.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleController.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleDifferential.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleEngine.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleTrack.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/VehicleTransmission.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/Wheel.cpp"
	"${JOLT_DIR}/Jolt/Physics/Vehicle/WheeledVehicleController.cpp"
	"${JOLT_DIR}/Jolt/RegisterTypes.cpp"
	"${JOLT_DIR}/Jolt/Renderer/DebugRenderer.cpp"
	"${JOLT_DIR}/Jolt/Renderer/DebugRendererPlayback.cpp"
	"${JOLT_DIR}/Jolt/Renderer/DebugRendererRecorder.cpp"
	"${JOLT_DIR}/Jolt/Renderer/DebugRendererSimple.cpp"
	"${JOLT_DIR}/Jolt/Skeleton/SkeletalAnimation.cpp"
	"${JOLT_DIR}/Jolt/Skeleton/Skeleton.cpp"
	"${JOLT_DIR}/Jolt/Skeleton/SkeletonMapper.cpp"
	"${JOLT_DIR}/Jolt/Skeleton/SkeletonPose.cpp"
	"${JOLT_DIR}/Jolt/TriangleSplitter/TriangleSplitter.cpp"
	"${JOLT_DIR}/Jolt/TriangleSplitter/TriangleSplitterBinning.cpp"
	"${JOLT_DIR}/Jolt/TriangleSplitter/TriangleSplitterMean.cpp"
)

add_library(jolt STATIC ${JOLT_SOURCES})
set_target_properties(jolt PROPERTIES
	POSITION_INDEPENDENT_CODE ON
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
)
target_include_directories(jolt SYSTEM PUBLIC "${JOLT_DIR}")
target_precompile_headers(jolt PRIVATE "${JOLT_DIR}/Jolt/Jolt.h")

target_compile_definitions(jolt PUBLIC
	JPH_OBJECT_LAYER_BITS=16
	"$<$<CONFIG:Debug>:JPH_DEBUG;JPH_ENABLE_ASSERTS>"
)
if(DF3_ENABLE_ASAN OR UseAddressSanitizer)
	target_compile_definitions(jolt PUBLIC
		JPH_DISABLE_TEMP_ALLOCATOR
		JPH_DISABLE_CUSTOM_ALLOCATOR
	)
endif()

if(MSVC)
	target_compile_options(jolt PRIVATE /W0)
else()
	target_compile_options(jolt PRIVATE -w)
	if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i[3-6]86|x86)$")
		target_compile_options(jolt PUBLIC -msse2 -mfpmath=sse)
	endif()
endif()

if(NOT WIN32)
	find_package(Threads REQUIRED)
	target_link_libraries(jolt PUBLIC Threads::Threads)
endif()
