set(TEST_TYPE "PERFORMANCE")

set(tests
  boundingbox_camera
  lidar_visual
  scene_factory
  segmentation_camera
  thermal_camera
)

foreach(test ${tests})
  gz_rendering_test(
    TYPE ${TEST_TYPE}
    SOURCE ${test}
    LIB_DEPS
      gz-plugin::loader
      gz-common::gz-common
      ${PROJECT_LIBRARY_TARGET_NAME}
  )
endforeach()
