// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.hardware.display.DisplayManager;
import android.util.Log;
import android.view.Display;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Enumeration;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Hardware rendering (gpu/README.md): the GPU's host, a process of this app beside iOS's.
 * The package carries it as three native libraries, the one place an app may execute a
 * file from: libgpuhost.so (gpu-host), libreims_vgpu.so (the library it holds the device
 * of) and libreims_vgpu_compile.so (the library's shader compile helper). iOS's side, the
 * Metal bundle, is among the package's assets and goes into the root at every boot, so
 * the two ends are always of one build.
 */
final class Gpu {
    private static final String TAG = "iDroid";
    /** The host's socket, in the abstract namespace: this app's processes alone may connect. */
    private static final String SOCKET = "@dev.idroid.panel.gpu";
    private static final String BUNDLE = "assets/gpu/reims-graphics.bundle/";
    static final String[] PROGRAMS = {"libgpuhost.so", "libreims_vgpu_compile.so", "libidroidrelay.so"};

    private Gpu() { }

    /**
     * Starts the host and returns ikernel's options for a boot that draws with it; none
     * where there is no host to start (a package built without it, a file `no-gpu` beside
     * the root, a GPU the library does not take): iOS then draws on the CPU.
     */
    static List<String> start(Context c, File home) {
        String libs = c.getApplicationInfo().nativeLibraryDir;
        File host = new File(libs, "libgpuhost.so");
        if (!host.exists() || new File(home, "no-gpu").exists()) return Collections.emptyList();
        try {
            installBundle(c, new File(home, "root/System/Library/Extensions/reims-graphics.bundle"));
            List<String> cmd = new ArrayList<>();
            cmd.add(host.getPath());
            List<String> flags = Kernel.lines(new File(home, "gpu-host.args"));
            if (flags.isEmpty()) cmd.add("-v"); else cmd.addAll(flags);
            Collections.addAll(cmd, "--display", libs + "/libidroidrelay.so", SOCKET);
            if (startHost(c, home, cmd, "gpu-host") != null) return options(c);
        } catch (IOException e) {
            Log.w(TAG, "no GPU's host: drawing on the CPU", e);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        Log.w(TAG, "the GPU's host did not start: drawing on the CPU");
        return Collections.emptyList();
    }

    enum Probe { YES, NO_HOST, REFUSED }

    /** Use exactly the same backend selection as the actual boot. */
    static Probe probe(Context c) {
        File host = new File(c.getApplicationInfo().nativeLibraryDir, "libgpuhost.so");
        if (!host.exists()) return Probe.NO_HOST;
        Process p = null;
        try {
            p = startHost(c, Kernel.home(c),
                    java.util.Arrays.asList(host.getPath(), "-v", SOCKET + "-probe"), "gpu-probe");
            return p != null ? Probe.YES : Probe.REFUSED;
        } catch (IOException e) {
            Log.w(TAG, "the GPU's probe did not start", e);
            return Probe.REFUSED;
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return Probe.REFUSED;
        } finally {
            if (p != null) p.destroy();
        }
    }

    /**
     * Prefer the Android system Vulkan driver. If it refuses, try the optional app-local
     * Turnip package with uncalibrated GPU timing enabled. Keep the two caches separate.
     * A file no-turnip disables the experimental backend; no-gpu still disables GPU boot.
     */
    private static Process startHost(Context c, File home, List<String> cmd, String logName)
            throws IOException, InterruptedException {
        File libs = new File(c.getApplicationInfo().nativeLibraryDir);
        File loader = new File(libs, "libidroid_vulkan_loader.so");
        File driver = new File(libs, "libidroid_turnip_vulkan_freedreno.so");
        File log = new File(home, logName + ".log");
        Process p = attempt(cmd, new File(home, "gpu"), log, null, null);
        if (p != null) {
            Log.i(TAG, "GPU backend: system Vulkan");
            return p;
        }
        if (!loader.isFile() || !driver.isFile() || new File(home, "no-turnip").exists()) return null;

        File old = new File(home, logName + "-system.log");
        if (log.exists() && !log.renameTo(old)) {
            Log.w(TAG, "cannot preserve system Vulkan log; skipping Turnip");
            return null;
        }
        File dir = new File(home, "gpu-turnip");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        File manifest = new File(dir, "icd.json");
        // The driver path is fixed to a native library shipped in this APK, not user input.
        String json = "{\"file_format_version\":\"1.0.0\",\"ICD\":{\"library_path\":"
                + org.json.JSONObject.quote(driver.getAbsolutePath())
                + ",\"api_version\":\"1.4.0\"}}";
        try (FileOutputStream out = new FileOutputStream(manifest)) {
            out.write(json.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
        // The generic Turnip ICD supplied here has no Android WSI swapchain. Do not
        // claim direct display ownership: ikernel's panel link can read back the
        // GPU-rendered IOSurface and deliver it to the Android view instead.
        List<String> turnipCmd = new ArrayList<>(cmd);
        int display = turnipCmd.indexOf("--display");
        if (display >= 0) {
            turnipCmd.remove(display + 1);
            turnipCmd.remove(display);
        }
        p = attempt(turnipCmd, dir, log, loader, manifest);
        if (p != null) Log.i(TAG, "GPU backend: app-local Mesa Turnip (panel readback, uncalibrated GPU times)");
        return p;
    }

    private static Process attempt(List<String> cmd, File dir, File log, File loader, File manifest)
            throws IOException, InterruptedException {
        File tmp = new File(dir, "tmp");
        if (!tmp.isDirectory() && !tmp.mkdirs()) throw new IOException("cannot create " + tmp);
        ProcessBuilder b = new ProcessBuilder(cmd).directory(dir)
                .redirectErrorStream(true).redirectOutput(log);
        java.util.Map<String, String> env = b.environment();
        env.put("HOME", dir.getPath());
        env.put("TMPDIR", tmp.getPath());
        env.remove("IDROID_VULKAN_LOADER");
        env.remove("VK_DRIVER_FILES");
        env.remove("VK_ICD_FILENAMES");
        env.remove("M2V_ALLOW_UNCALIBRATED_GPU");
        // Experimental XR10 Shared surface and Private writes. Retain the conservative
        // allocation/dispatch refusals and a local opt-out for this test build.
        env.remove("M2V_ENABLE_XR10_SURFACE_STORAGE");
        env.remove("M2V_ENABLE_XR10_PRIVATE_STORAGE");
        if (!new File(dir.getParentFile(), "no-xr10-storage").exists()) {
            env.put("M2V_ENABLE_XR10_SURFACE_STORAGE", "1");
            env.put("M2V_ENABLE_XR10_PRIVATE_STORAGE", "1");
        }
        if (loader != null) {
            env.put("IDROID_VULKAN_LOADER", loader.getAbsolutePath());
            env.put("VK_DRIVER_FILES", manifest.getAbsolutePath());
            env.put("M2V_ALLOW_UNCALIBRATED_GPU", "1");
        }
        Process p = b.start();
        boolean ready = false;
        try {
            for (int i = 0; i < 150 && p.isAlive(); i++) {
                if (says(log, "listening on")) {
                    ready = true;
                    return p;
                }
                Thread.sleep(100);
            }
            return null;
        } finally {
            if (!ready) {
                p.destroy();
                if (!p.waitFor(2, java.util.concurrent.TimeUnit.SECONDS)) {
                    p.destroyForcibly();
                    if (!p.waitFor(2, java.util.concurrent.TimeUnit.SECONDS))
                        throw new IOException("GPU host did not stop");
                }
            }
        }
    }

    /** What scripts/boot-gpu.sh gives ikernel, and why, is said there. */
    private static List<String> options(Context c) {
        List<String> o = new ArrayList<>();
        Collections.addAll(o, "--gpu", SOCKET, "--gpu-not", "cameracaptured",
                "--guest-env", "CA_DISABLE_PRECOMPILED_PIPELINES=1",
                "--guest-env", "CA_DISABLE_COMPRESSED_CG_IMAGES=1",
                "--guest-env", "RB_DISABLE_GPU=1",
                "--guest-env", "CA_DISABLE_COMPUTE_BLUR=1");
        // iOS draws as often as this screen refreshes at its fastest.
        float fastest = 0;
        Display d = c.getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);
        if (d != null) for (Display.Mode m : d.getSupportedModes()) fastest = Math.max(fastest, m.getRefreshRate());
        if (Math.round(fastest) > 60) Collections.addAll(o, "--refresh", String.valueOf(Math.round(fastest)));
        return o;
    }

    /** The bundle's files out of the package into `to`, where they differ. */
    private static void installBundle(Context c, File to) throws IOException {
        try (ZipFile apk = new ZipFile(c.getApplicationInfo().sourceDir)) {
            for (Enumeration<? extends ZipEntry> all = apk.entries(); all.hasMoreElements(); ) {
                ZipEntry e = all.nextElement();
                if (e.isDirectory() || !e.getName().startsWith(BUNDLE)) continue;
                File f = new File(to, e.getName().substring(BUNDLE.length()));
                if (!f.getCanonicalPath().startsWith(to.getCanonicalPath() + File.separator)) continue;
                f.getParentFile().mkdirs();
                try (InputStream in = apk.getInputStream(e)) {
                    byte[] bytes = readAll(in);
                    if (f.exists() && f.length() == bytes.length && java.util.Arrays.equals(bytes, readAll(f))) continue;
                    // A new file, not the old one written over: a process that has it mapped keeps its own.
                    File fresh = new File(f.getPath() + ".new");
                    try (OutputStream out = new FileOutputStream(fresh)) {
                        out.write(bytes);
                    }
                    if (!fresh.renameTo(f)) throw new IOException("cannot put " + f + " in place");
                }
            }
        }
    }

    private static byte[] readAll(InputStream in) throws IOException {
        java.io.ByteArrayOutputStream all = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        for (int n; (n = in.read(buf)) > 0; ) all.write(buf, 0, n);
        return all.toByteArray();
    }

    private static byte[] readAll(File f) throws IOException {
        try (InputStream in = new java.io.FileInputStream(f)) {
            return readAll(in);
        }
    }

    private static boolean says(File log, String what) {
        try (RandomAccessFile r = new RandomAccessFile(log, "r")) {
            byte[] b = new byte[(int) Math.min(r.length(), 65536)];
            r.readFully(b);
            return new String(b, java.nio.charset.StandardCharsets.ISO_8859_1).contains(what);
        } catch (IOException e) {
            return false;
        }
    }
}
