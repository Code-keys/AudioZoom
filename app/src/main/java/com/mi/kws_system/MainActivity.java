package com.mi.kws_system;

import android.annotation.SuppressLint;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import com.google.android.material.bottomnavigation.BottomNavigationView;

import androidx.appcompat.app.ActionBar;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.app.ActivityCompat;
import androidx.navigation.NavController;
import androidx.navigation.Navigation;
import androidx.navigation.ui.AppBarConfiguration;
import androidx.navigation.ui.NavigationUI;

import com.mi.kws_system.databinding.ActivityMainBinding;
import com.mi.kws_system.ui.home.AudioTracker;

public class MainActivity extends AppCompatActivity {
    private static final String TAG = "XCX " + MainActivity.class.getName();
    private ActivityMainBinding binding;

    @Override
    protected void onCreate(Bundle savedInstanceState){
        super.onCreate(savedInstanceState);

        binding = ActivityMainBinding.inflate(getLayoutInflater());
        setContentView(binding.getRoot());
        ActionBar actionBar = getSupportActionBar();
        if (actionBar != null) actionBar.hide();

        InitAllResource();

        int RECORD_AUDIO_PERMISSION_REQUEST_CODE = 1;
        if (ActivityCompat.checkSelfPermission(this, android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            ActivityCompat.requestPermissions(this, new String[]{android.Manifest.permission.RECORD_AUDIO}, RECORD_AUDIO_PERMISSION_REQUEST_CODE);
            if (ActivityCompat.checkSelfPermission(this, android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
                Log.e(TAG, "initVoipAudioRecord: NO PERMISSION_GRANTED");
            }
        }

        BottomNavigationView navView = findViewById(R.id.nav_view);
        AppBarConfiguration appBarConfiguration = new AppBarConfiguration.Builder(
                R.id.navigation_home, R.id.navigation_dashboard, R.id.navigation_notifications).build();
        NavController navController = Navigation.findNavController(this, R.id.nav_host_fragment_activity_main);
        NavigationUI.setupActionBarWithNavController(this, navController, appBarConfiguration);
        NavigationUI.setupWithNavController(binding.navView, navController);
    }

    @SuppressLint("UnsafeDynamicallyLoadedCode")
    private void InitAllResource(){
        Utils.globalInit();
        Utils.prepareEnv(getBaseContext());
        Utils.exeAdbCmd("logcat -c");
        AudioTracker.context = getBaseContext();

        // 失效 ！！！
        addAdspLibraryPath(
                Utils.extCachePath + "/adspLibs/" +  ";/vendor/lib/rfsa/adsp/"
        );

        System.loadLibrary("c++");
        System.loadLibrary("dmabufheap");

        System.loadLibrary("SnpeHtpPrepare");
        System.loadLibrary("SnpeHtpV81Stub");
        System.loadLibrary("SNPE");

        System.loadLibrary("QnnHtpPrepare");
        System.loadLibrary("QnnHtp");
        System.loadLibrary("QnnHtpV81Stub");
        System.loadLibrary("QnnSystem");

        Utils.setupEnv(getBaseContext());
    }

    public static void addAdspLibraryPath(String path) throws RuntimeException {
        if (null != path && !path.isEmpty()) {
            String adspPath = Os.getenv("ADSP_LIBRARY_PATH");
            if (null == adspPath) {
                adspPath = "";
            }
            try {
                adspPath = path + ";" + "/odm/lib/rfsa/adsp;/vendor/lib/rfsa/adsp/;/system/lib/rfsa/adsp;/system/vendor/lib/rfsa/adsp;/dsp";
                Os.setenv("ADSP_LIBRARY_PATH", adspPath, true);
                Log.d(TAG, "current adsp path is " + Os.getenv("ADSP_LIBRARY_PATH"));
            } catch (ErrnoException var3) {
                ErrnoException e = var3;
                throw new RuntimeException(e);
            }
        } else {
            Log.e(TAG, "addAdspLibraryPath: The param path is null or empty");
        }
    }
}