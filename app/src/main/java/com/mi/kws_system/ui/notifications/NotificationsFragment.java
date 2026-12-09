package com.mi.kws_system.ui.notifications;
import static com.mi.kws_system.Utils.DrawPoints;
import static com.mi.kws_system.Utils.safe_sleep;

import com.github.mikephil.charting.charts.ScatterChart;
import com.mi.kws_system.Utils;
import com.mi.kws_system.algoes.denoise_system;
import com.mi.kws_system.algoes.tunning_system;
import com.mi.kws_system.ui.dashboard.AudioRecorder;
import com.mi.kws_system.ui.home.AudioTracker;

import android.media.AudioTrack;
import android.os.Bundle;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.Switch;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentActivity;

import com.mi.kws_system.databinding.FragmentNotificationsBinding;

public class NotificationsFragment extends Fragment
{
    private static String TAG = "XCX Tunning: ";
    private FragmentNotificationsBinding binding;
    public static FragmentActivity activity = null;
    public static boolean active = false;
    private ScatterChart signal_view, extra_view;
    private CheckBox aec, anc, agc, vad;
    private Switch mic_one, mic_dual, mic_voip, spk_rx;

    private boolean isAec = false; boolean isAnc = false; boolean isAgc = false; boolean isVad = false; boolean ear_callback=false;

    private AudioThreadTX mAudioThreadTX_A   = null;
    private AudioThreadTX mAudioThreadTX_AA  = null;
    private AudioThreadTX mAudioThreadTX_AAA = null;
    private AudioThreadTX mainThreadShow = null;
    private AudioTracker mAudioTracker = null;
    private AudioTracker mEarCallBack = null;

    public View onCreateView(@NonNull LayoutInflater inflater,
                             ViewGroup container, Bundle savedInstanceState) {
        binding = FragmentNotificationsBinding.inflate(inflater, container, false);
        View root = binding.getRoot();
        activity = getActivity();

        signal_view = binding.signal; extra_view = binding.extra;

        aec = binding.aec; anc = binding.anc; agc = binding.agc; vad= binding.vad;

        mic_one = binding.micC1; mic_dual = binding.micC2; mic_voip = binding.micVoip; spk_rx = binding.spkRx;

        aec.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                Log.d(TAG, "is Aec " + b); isAec = b;
            }
        });
        anc.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                Log.d(TAG, "is isAnc " + b); isAnc = b;
            }
        });
        agc.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                Log.d(TAG, "is isAgc " + b); isAgc = b; }
        });
        vad.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                Log.d(TAG, "is isVad " + b); isVad = b; }
        });

        CompoundButton.OnCheckedChangeListener checker = new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                if (b)
                    tunning_system.audioQualityDet(Utils.extCachePath + "POP4.wav", 0.f);
//                tunning_system.audioQualityDet(Utils.extCachePath + "cai-qin-du-kou-30s.wav", 0.f);
                else tunning_system.audioQualityDet(Utils.extCachePath + "ZERO4.wav", 0.f);
            }
        };
        CompoundButton.OnCheckedChangeListener playback = new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                if (b){
                    mAudioTracker = new AudioTracker("cai-qin-du-kou-30s.wav");
                    mAudioTracker.start();
                    new Thread(new Runnable() {
                        @Override
                        public void run() {
                            while (mAudioTracker.is_runing) mAudioTracker.write();
                        };
                    }).start();
                    Log.d(TAG, "mAudioTracker start+write !");
                }else{
                    mAudioTracker.release();
                    Log.d(TAG, "mAudioTracker releaseed !");
                }
            }
        };
        CompoundButton.OnCheckedChangeListener sig_record = new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b)  {
                if (b){
                    if (mAudioThreadTX_A == null)
                        mAudioThreadTX_A = new AudioThreadTX("TASK_TUNIING-MIC-1-with_raw.pcm");
                    mAudioThreadTX_A.start();
                    mainThreadShow = mAudioThreadTX_A;
                }else{
                    mainThreadShow = null;
                    mAudioThreadTX_A.interrupt();
                    mAudioThreadTX_A._exit = true;
                    mAudioThreadTX_A = null;
                }
            }
        };
        CompoundButton.OnCheckedChangeListener dual_record = new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b)  {
                if (b){
                    if (mAudioThreadTX_AA == null)
                        mAudioThreadTX_AA = new AudioThreadTX("TASK_TUNIING-MIC-2-with_aaa.pcm");
                    mAudioThreadTX_AA.start();
                    mainThreadShow = mAudioThreadTX_AA;
                }else{
                    mainThreadShow = null;
                    mAudioThreadTX_AA.interrupt();
                    mAudioThreadTX_AA._exit = true;
                    mAudioThreadTX_AA = null;
                }
            }
        };
        CompoundButton.OnCheckedChangeListener voip_record  = new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                if (b){
                    if (mAudioThreadTX_AAA == null)
                        mAudioThreadTX_AAA = new AudioThreadTX("TASK_TUNIING-MIC-2-with_voip.pcm");
                    mAudioThreadTX_AAA.start();
                    mainThreadShow = mAudioThreadTX_AAA;
                }else{
                    mainThreadShow = null;
                    mAudioThreadTX_AAA.interrupt();
                    mAudioThreadTX_AAA._exit = true;
                    mAudioThreadTX_AAA = null;
                }
            }
        };
        spk_rx.setOnCheckedChangeListener( playback );
        mic_one.setOnCheckedChangeListener( sig_record );
        mic_dual.setOnCheckedChangeListener( dual_record );
        mic_voip.setOnCheckedChangeListener( voip_record );

        /*
        * ACDB 修改
        *       DUALADC 通路， bypass 所有 滤波操作； 直连到后面
        *
        * audio_policy_configuration.xml 修改
        *       修改 voip_tx / voip_record 节点， 将 支持的 通道数改为 AUDIO_CHANNEL_IN_STEREO
        *       <mixPort name="voip_tx" role="sink" flags="AUDIO_INPUT_FLAG_VOIP_TX">
                        <profile name="" format="AUDIO_FORMAT_PCM_16_BIT"
                                samplingRates="8000 16000 32000 48000" channelMasks="AUDIO_CHANNEL_IN_STEREO"/>
        * */

        return root;
    }

    private class AudioThreadTX extends Thread
    {
        private AudioRecorder recorder = null;
        private boolean _exit = false, _isleep = false;
        private float[] floatData = null;
        private float[] SpecData = null;
        private int n_fft = 0, hop=256;
        private String sess = "";

        AudioThreadTX(String session){
            _exit =  _isleep = false;
            sess = session;     setName( session );
            AudioRecorder.context = getContext();
            recorder = new AudioRecorder(session + ".pcm");
            floatData = new float[recorder.all_offset / recorder.getBitWtdth()];
            SpecData = new float[recorder.all_offset / recorder.getBitWtdth()];
            Log.d(TAG, "AudioThreadTX " + session + " inited, " + floatData + ","+ SpecData+","+floatData.length);
            recorder.start();
        }

        @Override
        public void run()
        {
            if (recorder == null)       return;
            while (!_exit && recorder != null)
            {
                if (_isleep)            safe_sleep(10);
                else {
                    recorder.read();
                    if (ear_callback)
                        if(mEarCallBack == null){
                            mEarCallBack = new AudioTracker("earCallBack_stream", recorder.sr, recorder.ch == 16 ? 4 : 12,  recorder.enc /*recorder.enc*/ /*FLOAT*/);
                            mEarCallBack.start();
                        } else {
                            mEarCallBack.at.write( recorder.audioRecordData, 0, recorder.audioRecordData.length, AudioTrack.WRITE_NON_BLOCKING);
                        }

                    if ( NotificationsFragment.active && recorder.cur_offset == recorder.all_offset)
                    {
                        Utils.mfc(recorder.audioRecordData, floatData, recorder.all_offset, recorder.getBitWtdth());
                        if (sess.contains("with_stft"))
                            n_fft = Utils.stft(floatData, floatData.length, SpecData, hop * 2, hop);
                        else if (sess.contains("with_aaa") || sess.contains("with_voip")){
                            int type = 0x1 << 3;
                            int flags = (isVad ? 0x1 : 0) << 8
                                    |  (isAec ? 0x1 : 0) << 9
                                    | (isAnc ? 0x1 : 0) << 10
                                    | (isAgc ? 0x1 : 0) << 11  |  type;
                            tunning_system.audio_AAA(flags, floatData, floatData.length, SpecData, SpecData.length);
                        }
                        else if (sess.contains("with_raw")){
                            int type = 0x4;
                            int flags = (isVad ? 0x1 : 0) << 8
                                    | (isAnc ? 0x1 : 0) << 10
                                    | (isAgc ? 0x1 : 0) << 11  |  type;
                            tunning_system.audio_AAA(flags, floatData, floatData.length, SpecData, SpecData.length);
//                            tunning_system.audio_AAA_S16(flags, recorder.audioRecordData, recorder.audioRecordData.length, SpecData, SpecData.length);
                        }
                        if ( mainThreadShow == this )
                            activity.runOnUiThread(new Runnable() {
                                @Override
                                public void run() {
                                    DrawPoints( signal_view, floatData, floatData.length );
                                    if (SpecData != null)
                                        DrawPoints( extra_view, SpecData, SpecData.length );
                                }
                            });
                    }

                }
            }
            recorder.stop();
            super.run();
        }
    }
    @Override
    public void onResume() {
        super.onResume();
        active = true;
        activity = getActivity();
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
    }
}