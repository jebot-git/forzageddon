package io.github.jebotgit.forzageddon;

import android.app.NativeActivity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.usb.*;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeoutException;

/** Foreground USB host for a physical G29. The USB worker owns both endpoints. */
public final class WheelActivity extends NativeActivity {
    private static final String TAG = "FZG29";
    private static final String PERMISSION = "io.github.jebotgit.forzageddon.G29_PERMISSION";
    private static final int LOGITECH = 0x046d, G29 = 0xc24f, DRIVING_FORCE = 0xc294;
    private static final byte[] STOP = {0x13, 0, 0, 0, 0, 0, 0};
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Set<String> attempted = new HashSet<>();
    private final Set<String> completed = new HashSet<>();
    private UsbManager manager;
    private volatile Session current;
    private boolean resumed;

    // getVersion() is the Android display form of bcdDevice. Verify the raw
    // descriptor as well before sending either mode-switch command.
    private static boolean candidate(UsbDevice d) {
        if (d.getVendorId() != LOGITECH) return false;
        if (d.getProductId() == G29) return true;
        if (d.getProductId() != DRIVING_FORCE) return false;
        String version = d.getVersion();
        return version != null && (version.matches("13\\.5[0-7]") || version.startsWith("89."));
    }

    private final Runnable scan = new Runnable() {
        @Override public void run() {
            main.removeCallbacks(this);
            if (!resumed || manager == null) return;
            if (current == null) discover();
            main.postDelayed(this, 2000);
        }
    };
    private final BroadcastReceiver receiver = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            if (UsbManager.ACTION_USB_DEVICE_DETACHED.equals(i.getAction())) {
                UsbDevice unplugged = i.getParcelableExtra(UsbManager.EXTRA_DEVICE);
                if (unplugged != null && !manager.getDeviceList().containsKey(unplugged.getDeviceName())) {
                    attempted.remove(unplugged.getDeviceName());
                    completed.remove(unplugged.getDeviceName());
                    Session s = current;
                    if (s != null && unplugged.equals(s.device)) stopSession();
                }
            }
            scan.run(); // Always check the manager's actual permission and device list.
        }
    };

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        manager = (UsbManager)getSystemService(USB_SERVICE);
        IntentFilter filter = new IntentFilter(PERMISSION);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(receiver, filter);
    }
    @Override protected void onResume() { super.onResume(); resumed = true; scan.run(); }
    @Override protected void onPause() {
        resumed = false;
        main.removeCallbacks(scan);
        stopSession();
        super.onPause();
    }
    @Override protected void onDestroy() {
        main.removeCallbacks(scan);
        unregisterReceiver(receiver);
        stopSession();
        worker.shutdown();
        super.onDestroy();
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        if (!focused) resetG29();
        super.onWindowFocusChanged(focused);
    }
    private void stopSession() {
        Session s = current;
        current = null;
        if (s != null) { s.running = false; s.reset(); }
    }

    private void discover() {
        Map<String, UsbDevice> devices = manager.getDeviceList();
        attempted.retainAll(devices.keySet());
        completed.retainAll(devices.keySet());
        for (UsbDevice device : devices.values()) {
            if (!candidate(device)) continue;
            String name = device.getDeviceName();
            if (completed.contains(name)) continue;
            if (!manager.hasPermission(device)) {
                if (attempted.add(name)) {
                    PendingIntent reply = PendingIntent.getBroadcast(this, device.getDeviceId(),
                            new Intent(PERMISSION).setPackage(getPackageName()), PendingIntent.FLAG_IMMUTABLE);
                    try { manager.requestPermission(device, reply); }
                    catch (RuntimeException e) { Log.w(TAG, "USB permission request failed", e); }
                }
                continue;
            }
            Session s = new Session(device);
            current = s;
            worker.execute(() -> {
                boolean retry = false;
                try { s.runUsb(manager); }
                catch (RuntimeException e) { Log.w(TAG, "Wheel connection ended", e); retry = true; }
                finally {
                    s.running = false;
                    final boolean retryAfterError = retry;
                    main.post(() -> {
                        if (current != s) return;
                        current = null;
                        if (!retryAfterError) {
                            // A successful mode switch or an incompatible interface should
                            // be tried again only when a different device enumerates.
                            completed.add(name);
                        }
                    });
                }
            });
            break;
        }
    }

    // Called from the NativeActivity's OpenXR thread.
    public int pollG29(byte[] destination) {
        Session s = current;
        return s == null ? -1 : s.poll(destination);
    }
    public void setG29Output(byte[] command) {
        Session s = current;
        if (s != null) s.output(command);
    }
    public void resetG29() {
        Session s = current;
        if (s != null) s.reset();
    }

    private static final class Session {
        final UsbDevice device;
        volatile boolean running = true;
        private boolean ready, reset = true, enableOutput, stopPending;
        private final byte[][] reports = new byte[32][64];
        private final int[] lengths = new int[reports.length];
        private int head, count;
        private byte[] desired = STOP;
        private long torqueAt, inputAt;
        private int reportBytes;
        private static final long WATCHDOG_MS = 150;
        Session(UsbDevice d) { device = d; }

        synchronized void reset() {
            reset = true;
            count = head = 0;
            desired = STOP;
            torqueAt = inputAt = 0;
            stopPending = true;
            enableOutput = false;
        }
        synchronized void accept(ByteBuffer bytes) {
            int n = bytes.position();
            if (!running || n < 9 || n > 64 || (bytes.get(0) & 15) > 8) return;
            // Keep button/hat edges but coalesce consecutive axis samples.
            if (count > 0) {
                int tail = (head + count - 1) % reports.length;
                byte[] previous = reports[tail];
                if (n == lengths[tail] && bytes.get(0) == previous[0] &&
                        bytes.get(1) == previous[1] && bytes.get(2) == previous[2] &&
                        bytes.get(3) == previous[3]) {
                    bytes.flip();
                    bytes.get(previous, 0, n);
                    inputAt = SystemClock.elapsedRealtime();
                    return;
                }
            }
            if (count == reports.length) reset(); // Drop the backlog and re-arm from the latest state.
            int at = (head + count) % reports.length;
            bytes.flip();
            bytes.get(reports[at], 0, n);
            lengths[at] = n;
            inputAt = SystemClock.elapsedRealtime();
            count++;
        }
        synchronized int poll(byte[] dest) {
            if (!running || !ready) return -1;
            if (reset) { reset = false; return -2; }
            if (count == 0) return 0;
            int n = lengths[head];
            if (dest == null || dest.length < n) { reset(); return -2; }
            System.arraycopy(reports[head], 0, dest, 0, n);
            head = (head + 1) % reports.length;
            count--;
            enableOutput = true;
            return n;
        }
        synchronized void output(byte[] cmd) {
            if (!running || !ready || !enableOutput || cmd == null || cmd.length != 7 ||
                    cmd[0] != 0x11 || cmd[1] != 0x08) {
                if (desired != STOP) stopPending = true;
                desired = STOP;
                torqueAt = 0;
                return;
            }
            if (!Arrays.equals(cmd, desired)) desired = cmd.clone();
            torqueAt = SystemClock.elapsedRealtime();
        }
        synchronized byte[] desired(long now) {
            if (stopPending) { stopPending = false; return STOP; }
            if (desired != STOP && now - inputAt >= 300) {
                reset();
                return STOP;
            }
            return running && now - torqueAt < WATCHDOG_MS ? desired : STOP;
        }

        void runUsb(UsbManager manager) {
            UsbInterface iface = null;
            UsbEndpoint input = null, output = null;
            for (int i = 0; i < device.getInterfaceCount(); i++) {
                UsbInterface candidate = device.getInterface(i);
                if (candidate.getId() != 0 || candidate.getAlternateSetting() != 0 ||
                        candidate.getInterfaceClass() != UsbConstants.USB_CLASS_HID) continue;
                iface = candidate;
                for (int j = 0; j < iface.getEndpointCount(); j++) {
                    UsbEndpoint ep = iface.getEndpoint(j);
                    if (ep.getType() != UsbConstants.USB_ENDPOINT_XFER_INT) continue;
                    if (ep.getDirection() == UsbConstants.USB_DIR_IN) input = ep;
                    else output = ep;
                }
                break;
            }
            if (input == null || input.getMaxPacketSize() > 64) return;
            UsbDeviceConnection conn = manager.openDevice(device);
            if (conn == null) throw new IllegalStateException("USB open failed");
            boolean claimed = false;
            try {
                byte[] raw = conn.getRawDescriptors();
                if (raw == null || raw.length < 18 || raw[0] != 18 || raw[1] != 1) return;
                int bcd = (raw[12] & 255) | ((raw[13] & 255) << 8);
                boolean compatibility = device.getProductId() == DRIVING_FORCE;
                if (compatibility && (bcd & 0xfff8) != 0x1350 && (bcd & 0xff00) != 0x8900) return;
                if (!running) return;
                claimed = conn.claimInterface(iface, true);
                if (!claimed) throw new IllegalStateException("USB HID claim failed");
                reportBytes = readOutputSize(conn, iface, raw);
                if (reportBytes < 7 || reportBytes > 64 ||
                        (output != null && reportBytes > output.getMaxPacketSize())) {
                    reportBytes = 0;
                    Log.w(TAG, "Wheel HID output layout unavailable");
                }
                if (compatibility) {
                    if (reportBytes == 0) return;
                    // Linux hid-lg4ff's transient G29 autoswitch. Native mode re-enumerates
                    // with a new device ID and Android will ask for its own permission.
                    if (!send(conn, iface, output, new byte[]{(byte)0xf8, 0x0a, 0, 0, 0, 0, 0}, null))
                        throw new IllegalStateException("G29 mode preparation failed");
                    // The second command can disconnect the wheel before USB completion.
                    if (running) send(conn, iface, output, new byte[]{(byte)0xf8, 0x09, 0x05, 0x01, 0x01, 0, 0}, null);
                    return;
                }
                stream(conn, iface, input, output);
            } finally {
                synchronized (this) { ready = false; reset(); }
                try { if (claimed) conn.releaseInterface(iface); }
                finally { conn.close(); }
            }
        }

        private int readOutputSize(UsbDeviceConnection conn, UsbInterface iface, byte[] raw) {
            // Locate this interface's advertised HID report descriptor length.
            boolean matched = false;
            for (int i = 0; i + 2 <= raw.length;) {
                int len = raw[i] & 255, type = raw[i + 1] & 255;
                if (len < 2 || i + len > raw.length) break;
                if (type == 4 && len >= 9)
                    matched = (raw[i + 2] & 255) == iface.getId() && raw[i + 3] == 0;
                if (matched && type == 0x21 && len >= 9) {
                    for (int j = i + 6; j + 3 <= i + len; j += 3) {
                        if (raw[j] != 0x22) continue;
                        int size = (raw[j + 1] & 255) | ((raw[j + 2] & 255) << 8);
                        if (size < 1 || size > 4096) return 0;
                        byte[] descriptor = new byte[size];
                        int n = conn.controlTransfer(0x81, 6, 0x2200, iface.getId(), descriptor, size, 100);
                        return n == size ? HidOutputSize.parse(descriptor) : 0;
                    }
                }
                i += len;
            }
            return 0;
        }

        // Maintain one queued interrupt IN request, including while waiting for
        // an interrupt OUT completion. A USB I/O timeout never blocks the XR thread.
        private final class Reader implements AutoCloseable {
            final UsbRequest request = new UsbRequest();
            final ByteBuffer buffer;
            final UsbDeviceConnection conn;
            boolean pending;
            Reader(UsbDeviceConnection conn, UsbEndpoint in) {
                this.conn = conn;
                buffer = ByteBuffer.allocateDirect(in.getMaxPacketSize());
                if (!request.initialize(conn, in)) throw new IllegalStateException("USB read init failed");
            }
            void queue() {
                buffer.clear();
                if (!request.queue(buffer)) throw new IllegalStateException("USB read queue failed");
                pending = true;
            }
            void completed() { pending = false; accept(buffer); if (running) queue(); }
            @Override public void close() {
                try { if (pending) cancelAndDrain(conn, request, null); }
                finally { request.close(); }
            }
        }
        private void cancelAndDrain(UsbDeviceConnection conn, UsbRequest request, Reader reader) {
            if (conn.getFileDescriptor() < 0) return;
            request.cancel();
            long deadline = SystemClock.elapsedRealtime() + 45;
            try {
                for (;;) {
                    long left = deadline - SystemClock.elapsedRealtime();
                    if (left <= 0) break;
                    UsbRequest done = conn.requestWait(left);
                    if (done == request) return;
                    if (done == null) break;
                    if (reader != null && done == reader.request) reader.completed();
                }
            } catch (TimeoutException ignored) { }
            // Closing the device terminates kernel-owned URBs before their buffers are freed.
            conn.close();
            throw new IllegalStateException("USB cancellation timed out");
        }
        private boolean send(UsbDeviceConnection conn, UsbInterface iface, UsbEndpoint out, byte[] payload, Reader reader) {
            if (conn.getFileDescriptor() < 0 || reportBytes < payload.length) return false;
            payload = Arrays.copyOf(payload, reportBytes);
            if (out == null) return conn.controlTransfer(0x21, 9, 0x0200, iface.getId(), payload, payload.length, 45) == payload.length;
            UsbRequest request = new UsbRequest();
            try {
                ByteBuffer buffer = ByteBuffer.allocateDirect(payload.length);
                buffer.put(payload).flip();
                if (!request.initialize(conn, out) || !request.queue(buffer)) return false;
                long deadline = SystemClock.elapsedRealtime() + 45;
                try {
                    while (true) {
                        long left = deadline - SystemClock.elapsedRealtime();
                        if (left <= 0) break;
                        UsbRequest done = conn.requestWait(left);
                        if (done == request) return buffer.position() == payload.length;
                        if (done == null) break;
                        if (reader != null && done == reader.request) reader.completed();
                    }
                } catch (TimeoutException ignored) { }
                cancelAndDrain(conn, request, reader);
                return false;
            } finally { request.close(); }
        }
        private void stream(UsbDeviceConnection conn, UsbInterface iface, UsbEndpoint in, UsbEndpoint out) {
            try (Reader reader = new Reader(conn, in)) {
                reader.queue();
                byte[] sent = STOP;
                long lastWrite = 0;
                boolean forceEnabled = false;
                synchronized (this) { ready = true; }
                Log.i(TAG, "G29 USB interface claimed");
                try {
                    while (running) {
                        long now = SystemClock.elapsedRealtime();
                        byte[] target = desired(now);
                        if (reportBytes > 0 && target != sent && (target == STOP || now - lastWrite >= 20)) {
                            if (!forceEnabled && target != STOP) {
                                if (!send(conn, iface, out, new byte[]{(byte)0xf5, 0, 0, 0, 0, 0, 0}, reader)) {
                                    Log.w(TAG, "Wheel autocenter command failed; using input only");
                                    reportBytes = 0;
                                    continue;
                                }
                                forceEnabled = true;
                                target = desired(SystemClock.elapsedRealtime());
                            }
                            if (!send(conn, iface, out, target, reader)) {
                                // A failed interrupt transfer can still have reached the device.
                                // Issue STOP through the control endpoint before disabling output.
                                if (!send(conn, iface, null, STOP, reader))
                                    throw new IllegalStateException("USB motor stop failed");
                                Log.w(TAG, "Wheel torque command failed; using input only");
                                reportBytes = 0;
                                forceEnabled = false;
                                continue;
                            }
                            lastWrite = SystemClock.elapsedRealtime();
                            sent = target;
                        }
                        try {
                            UsbRequest done = conn.requestWait(20);
                            if (done == null) throw new IllegalStateException("USB read failed");
                            if (done == reader.request) reader.completed();
                        } catch (TimeoutException ignored) { }
                    }
                } finally {
                    if (forceEnabled) send(conn, iface, out, STOP, reader);
                }
            }
        }
    }
}
