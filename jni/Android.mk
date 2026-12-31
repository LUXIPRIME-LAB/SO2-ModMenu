LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := ravecheat
LOCAL_SRC_FILES := ravecheat.cpp
LOCAL_LDLIBS := -lEGL -lGLESv2 -llog -ldl
LOCAL_C_INCLUDES := $(LOCAL_PATH)/dobby
include $(BUILD_SHARED_LIBRARY)
