LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := ravecheat
LOCAL_SRC_FILES := \
    ravecheat.cpp \
    imgui/imgui.cpp \
    imgui/imgui_draw.cpp \
    imgui/imgui_tables.cpp \
    imgui/imgui_widgets.cpp \
    imgui/backends/imgui_impl_android.cpp \
    imgui/backends/imgui_impl_opengl3.cpp
LOCAL_LDLIBS := -lEGL -lGLESv3 -llog -ldl -landroid
LOCAL_CFLAGS := -DIMGUI_IMPL_OPENGL_ES3
LOCAL_C_INCLUDES := $(LOCAL_PATH)/imgui $(LOCAL_PATH)/imgui/backends
include $(BUILD_SHARED_LIBRARY)
