package com.mi.kws_system.ui.dashboard;

import com.google.android.material.button.MaterialButton;
import com.mi.kws_system.R;
import com.mi.kws_system.algoes.*;

import static com.mi.kws_system.Utils.safe_sleep;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.DialogInterface;
import android.media.AudioManager;
import android.os.Bundle;
import android.text.method.ScrollingMovementMethod;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AlertDialog;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentActivity;

import com.mi.kws_system.Utils;
import com.mi.kws_system.databinding.FragmentDashboardBinding;
import com.github.mikephil.charting.charts.ScatterChart;
import com.mi.kws_system.ui.home.AudioTracker;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;


public class DashboardFragment extends Fragment {
    private static final String TAG = "XCX " + DashboardFragment.class.getName();
    private FragmentDashboardBinding binding;
    private ScatterChart recorderChat;
    private Button recordBtn;
    private TextView mtTextview;
    private View dialogSettingView;
    private static boolean[] func_enable = new boolean[8];
    private static ArrayList<Thread> func_thread = new ArrayList<>();
    public static DashboardFragment self = null;
    public static boolean active = false;
    private static AudioThread activeRecord = null;
    private static FragmentActivity activity = null;

    public View onCreateView(@NonNull LayoutInflater inflater,
                             ViewGroup container, Bundle savedInstanceState) {
        binding = FragmentDashboardBinding.inflate(inflater, container, false);
        dialogSettingView = View.inflate(this.getContext(), R.layout.settings_dialog, null);

        View root = binding.getRoot();
        recorderChat = binding.recordChart;
        mtTextview = binding.mulTextview;
        mtTextview.setMovementMethod(ScrollingMovementMethod.getInstance());
        mtTextview.setOnLongClickListener(new View.OnLongClickListener() {
            @Override
            public boolean onLongClick(View view) {
                mtTextview.setText("");
                return false;
            }
        });

        CheckBox[] cbs = new CheckBox[]{binding.deNoise, binding.vad, binding.voicePrint, binding.keySpot, binding.speechText};
        for (int i = 0; i < cbs.length; i++) {
            int finalI = i;
            cbs[i].setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override
                public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                    Log.d(TAG, finalI + " " + b + " " +compoundButton.toString());
                    func_enable[finalI] = b;
                    if (finalI == 2){
                        if (b && vpnr_system.speaker_main.isEmpty()) DashboardFragment.self.alertVprintSettingDiag();
                    }
                }
            });
        }
        recordBtn = binding.btnDash; recordBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                if (activeRecord != null){
                    activeRecord._exit = true;
                    Utils.DrawPoints(recorderChat, new float[]{1.0f, 2.0f, 1.0f, 3.0f}, 4);
                    activeRecord = null;
                } else {
                    activeRecord = new AudioThread((LinearLayout) view.getParent());
                    activeRecord.start();
                }
            }
        });

        setUpExtraLogic();
        return root;
    }

    private void setUpExtraLogic() {
//        dashboardViewModel.getText().observe(getViewLifecycleOwner(), binding.textDash::setText);
        self = this;
        AudioRecorder.context = getContext();
        AudioRecorder.mAudioManager = (AudioManager) getContext().getSystemService(Context.AUDIO_SERVICE);
        DashboardFragment.activity = getActivity();

        if (func_thread.isEmpty()){
            denoise_system  t1 = new denoise_system();  t1.start();
            vad_system      t2 = new vad_system();      t2.start();
            vpnr_system     t3 = new vpnr_system();     t3.start();
            kws_system      t4 = new kws_system();      t4.start();
            stt_system      t5 = new stt_system();      t5.start();
            func_thread.add( (Thread) t1 );
            func_thread.add( (Thread) t2 );
            func_thread.add( (Thread) t3 );
            func_thread.add( (Thread) t4 );
            func_thread.add( (Thread) t5 );
        }
    }

    public static void updateView(String ui, Object result) {
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                switch (ui){
                case "mtTextview":
                    self.mtTextview.append((String)result);
                    break;
                case "recorderChat":
                    final float[] plot_data =  (float[]) result;
                    Utils.DrawPoints(self.recorderChat, plot_data, plot_data.length);
                    break;
                case "toast":
                    Toast.makeText(self.getContext(), (String) result, Toast.LENGTH_SHORT).show();
                    break;
                }
            }
        });
    }

    private void alertVprintSettingDiag() {
        EditText editT =  (EditText) dialogSettingView.findViewById(R.id.user_name);
        AlertDialog settingDialog = new AlertDialog.Builder(this.getContext())
                .setTitle("声纹录制系统")
                .setView(dialogSettingView)
                .setNeutralButton("录制", null)
                .setPositiveButton("录入", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialogInterface, int i) {
                        vpnr_system.speaker_main = String.valueOf(editT.getText());
                        Log.d(TAG, "修改用户名为：" + editT.getText());
                        if (vpnr_system.speaker_main.isEmpty()) vpnr_system.speaker_main = "chenxu15";
                        DashboardFragment.updateView("toast",
                                "vpnr_system trainning for ... " + vpnr_system.speaker_main);
                        vpnr_system.start_train();
                    }
                })
                .setNegativeButton("返回", null)
                .show();

        settingDialog.setCanceledOnTouchOutside(false);
        settingDialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                MaterialButton btn = (MaterialButton) view;
                Log.d(TAG, "BUTTON_NEUTRAL " + btn.toString());
                if (btn.getText() == "录制"){
                    btn.setText("停止录制");
                    vpnr_system.start_record_train();
                }else{
                    vpnr_system.stop_record();
                    btn.setText("录制");
                }
            }
        });
    }

    private class AudioThread extends Thread {
        private static final String TAG = "XCX AudioThread: ";
        public boolean _exit = false;
        private AudioRecorder recorder = null;
        public ArrayList<String> func_list   = new ArrayList<>();
        @SuppressLint("SetTextI18n")
        public AudioThread(LinearLayout linearLayout) {
//            plot = (ScatterChart) linearLayout.getChildAt(1);
            LinearLayout funTypes = (LinearLayout) linearLayout.getChildAt(5);
            for (int i = 0; i < funTypes.getChildCount(); i++) {
                CheckBox cb = (CheckBox) funTypes.getChildAt(i);
                if (cb.isChecked()) func_list.add((String) cb.getText());
                Log.d(TAG, "AudioThread " + funTypes.getChildAt(i).toString());
            }

            LinearLayout micTypes = (LinearLayout) linearLayout.getChildAt(4);
            for (int i = 0; i < micTypes.getChildCount(); i++) {
                Switch cb = (Switch) micTypes.getChildAt(i);
                String session = (String) cb.getText();
                if (cb.isChecked()){
                    if (func_enable[0]) session += "-with_clear";
                    if (func_enable[1]) session += "-with_vad";
                    if (func_enable[2]) session += "-with_vpr";
                    if (func_enable[3]) session += "-with_kws";
                    if (func_enable[4]) session += "-with_stt";
                    setName( session );
                    recorder = new AudioRecorder(session + ".pcm");
                    recorder.start();
                    return;
                }
            }
            _exit = true;
        }

        @SuppressLint("SetTextI18n")
        @Override
        public void run() {
            super.run();
            if (recorder == null) return;
            float[] floatData = new float[recorder.all_offset / recorder.getBitWtdth()];
            float[] cleanData = new float[recorder.all_offset / recorder.getBitWtdth()];
            while (!_exit && recorder != null) {
                if (!recorder.is_runing) safe_sleep(10);
                else {
                    recorder.read();
                    if (DashboardFragment.active && recorder.cur_offset == recorder.all_offset)
                    {
                        Utils.mfc(recorder.audioRecordData, floatData, recorder.all_offset, recorder.getBitWtdth());

                        float[] sink_buffer = floatData;
                        if (func_enable[0]){
                            if (0 == denoise_system.sd_gtcrn_infer(floatData, floatData.length, recorder.sr, cleanData))
                                sink_buffer = cleanData;
                        }
                        DashboardFragment.updateView("recorderChat", (Object) sink_buffer);

                        if (func_enable[1]){
                            vad_system.feed(sink_buffer, sink_buffer.length, recorder.sr);
                        }
                        if (func_enable[2]){
                            vpnr_system.test(sink_buffer, sink_buffer.length, recorder.sr);
                        }
                        if (func_enable[3]){
                            if (kws_system.feed(sink_buffer, sink_buffer.length, recorder.sr) > 0){
                                Log.d(TAG, "kws_system wake up ed");
                                new Thread(new Runnable() {
                                    @Override
                                    public void run() {
                                        Log.d(TAG, "MiWakeUp Set " + "/xiaoai_ZAI.wav");
                                        AudioTracker at = new AudioTracker("/xiaoai_ZAI.wav");
                                        try {
                                            at.write();
                                            at.write();
                                            at.write();
                                            Log.e(TAG, "MiWakeUp write " + 3);
                                            at.stop();
                                            at.release();
                                            Log.e(TAG, "MiWakeUp release " + 3);
                                        }catch (Exception e){
                                            Log.e(TAG, "MiWakeUp Failed " + e.toString());
                                        }
                                    }
                                }).start();
                            }
                        }
                        if (func_enable[4]){
                            stt_system.feed(sink_buffer, sink_buffer.length, recorder.sr);
                        }
                    }
                }
            }
            recorder.stop();
        }
    }

    @Override
    public void onResume() {
        super.onResume();
        active = true;
        DashboardFragment.activity = getActivity();
        Log.d(TAG, "onResume to DashboardFragment");
    }
    @Override
    public void onPause() {
        super.onPause();
        active = false;
        Log.d(TAG, "DashboardFragment leaved");
    }
    @Override
    public void onDestroyView() {
        super.onDestroyView();
        binding = null;
        Log.d(TAG, "DashboardFragment onDestroyView");
    }
}