package android.os;

public final class Handler {
    public Handler(Looper looper) { }
    public boolean postDelayed(Runnable runnable, long delayMillis) { return true; }
    public void removeCallbacks(Runnable runnable) { }
}
