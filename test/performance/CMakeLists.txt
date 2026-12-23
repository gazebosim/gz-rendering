set(TEST_TYPE "PERFORMANCE")

set(tests
<<<<<<< HEAD
=======
  boundingbox_camera
  lidar_visual
>>>>>>> 69a8470 (Ogre2: speed up lidar visual updates (#1444))
  scene_factory
  segmentation_camera
  thermal_camera
)

foreach(test ${tests})
  gz_rendering_test(
    TYPE ${TEST_TYPE}
    SOURCE ${test}
    LIB_DEPS
      gz-plugin${GZ_PLUGIN_VER}::loader
      gz-common${GZ_COMMON_VER}::gz-common${GZ_COMMON_VER}
      ${PROJECT_LIBRARY_TARGET_NAME}
  )
endforeach()
