# 源文件目录（子模块；Wi-Fi 参数使用 app_wifi.h 中的宏配置）
set(src_dirs
    "."
    "Board"
    "Drv"
    "Hal"
    "App"
    "Sta"
    "Rtos"
)

# 头文件目录
set(include_dirs
    "Board"
    "Drv"
    "Hal"
    "App"
    "Sta"
    "Rtos"
    "Config"
)

# 跟踪新增源文件，保持当前目录式组织。
foreach(src_dir IN LISTS src_dirs)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${src_dir}")
endforeach()

idf_component_register(SRC_DIRS ${src_dirs}
                       INCLUDE_DIRS ${include_dirs}
                       EMBED_TXTFILES "Sta/wifi_index.html")

# 将 main/spiffs_image/ 目录打包为 storage 分区的 SPIFFS 镜像，烧录时一并写入 flash
spiffs_create_partition_image(storage spiffs_image FLASH_IN_PROJECT)
