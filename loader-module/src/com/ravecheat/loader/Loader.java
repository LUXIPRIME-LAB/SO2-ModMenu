package com.ravecheat.loader;
public class Loader {
    static {
        try {
            java.io.File so = new java.io.File(
                "/data/data/com.axlebolt.standoff2/files/libravecheat.so");
            if (so.exists()) System.load(so.getAbsolutePath());
        } catch (Throwable t) {}
    }
}
