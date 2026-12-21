package app.slate;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

/** Keeps the connection alive while the app is minimized or the screen is locked. */
public final class TabletService extends Service implements Net.Listener {
    static final String ACTION_DISCONNECT = "app.slate.DISCONNECT";
    private static final String CHANNEL = "connection";
    private static final int ID = 1;

    @Override
    public void onCreate() {
        super.onCreate();
        Core.init(this);
        NotificationManager nm = getSystemService(NotificationManager.class);
        NotificationChannel ch = new NotificationChannel(CHANNEL, getString(R.string.notif_channel), NotificationManager.IMPORTANCE_LOW);
        ch.setShowBadge(false);
        nm.createNotificationChannel(ch);
        Core.net.addListener(this);
        Notification n = build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        else startForeground(ID, n);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_DISCONNECT.equals(intent.getAction())) Core.net.disconnectByUser();
        update();
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        Core.net.removeListener(this);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent i) { return null; }

    private Notification build() {
        Net n = Core.net;
        String text;
        if (n.state == Net.State.CONNECTED) {
            text = Ui.f(getString(R.string.notif_connected), "pc", n.pcName, "net", getString(n.viaUsb ? R.string.net_usb : R.string.net_wifi));
        } else if (n.state == Net.State.RECONNECTING) {
            text = getString(R.string.surf_status_reconnecting);
        } else {
            text = getString(R.string.notif_waiting);
        }
        Intent open = new Intent(this, MainActivity.class).setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        PendingIntent pOpen = PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.ic_writing)
                .setContentTitle(getString(R.string.app_name))
                .setContentText(text)
                .setOngoing(true)
                .setShowWhen(false)
                .setContentIntent(pOpen);
        if (n.state == Net.State.CONNECTED) {
            Intent dis = new Intent(this, TabletService.class).setAction(ACTION_DISCONNECT);
            PendingIntent pDis = PendingIntent.getService(this, 1, dis, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
            b.addAction(new Notification.Action.Builder(null, getString(R.string.notif_disconnect), pDis).build());
        }
        return b.build();
    }

    private void update() {
        getSystemService(NotificationManager.class).notify(ID, build());
    }

    public void onNetChanged() { update(); }
    public void onPairing(String pc, String code) {}
    public void onPairResult(boolean ok) {}
    public void onError(int stringId, String pc) {}
    public void onConnectionLost() {}
    public void onButtons() {}
}
