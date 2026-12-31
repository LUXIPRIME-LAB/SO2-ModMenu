LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := ravecheat
LOCAL_SRC_FILES := ravecheat.cpp
LOCAL_LDLIBS := -lEGL -lGLESv2 -llog -ldl -landroid
LOCAL_C_INCLUDES := $(LOCAL_PATH)/imgui $(LOCAL_PATH)/imgui/backends
include $(BUILD_SHARED_LIBRARY)
