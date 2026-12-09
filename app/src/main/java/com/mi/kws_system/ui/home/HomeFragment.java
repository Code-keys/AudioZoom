package com.mi.kws_system.ui.home;

import static com.mi.kws_system.Utils.safe_sleep;

import android.annotation.SuppressLint;
import android.content.Context;
import android.os.Bundle;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.util.Log;
import android.view.HapticFeedbackConstants;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentActivity;
import androidx.lifecycle.ViewModelProvider;

import com.mi.kws_system.Utils;
import com.mi.kws_system.algoes.audio_effects;
import com.mi.kws_system.ui.dashboard.ListAdapter;
import com.mi.kws_system.databinding.FragmentHomeBinding;

import java.util.ArrayList;
import java.util.Arrays;

import com.github.mikephil.charting.charts.ScatterChart;
public class HomeFragment extends Fragment {
    private static final String TAG = "XCX " + HomeFragment.class.getName();
    private static boolean active;
    public static AudioThread activeThread = null;
    public static HomeFragment self = null;
    public  static ArrayList<String> songs = new ArrayList<>();
    private static FragmentActivity activity = null;

    private FragmentHomeBinding binding;
    private ListView lView;
    private Button doPlayback;
    private ScatterChart playbackChart;

    public View onCreateView(@NonNull LayoutInflater inflater,
                             ViewGroup container, Bundle savedInstanceState) {
        binding = FragmentHomeBinding.inflate(inflater, container, false);
        View root = binding.getRoot();

        for(Switch effect: new Switch[]{binding.lowEnhance, binding.spatial, binding.popular, binding.custom})
        {
            effect.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override
                public void onCheckedChanged(CompoundButton compoundButton, boolean b)
                {
                    String current = (String) effect.getText();
                    if (b)
                        audio_effects.effect_uuid = current;
                    else
                        audio_effects.effect_uuid = null;
                    Log.d(TAG, "setOnCheckedChangeListener: " + audio_effects.effect_chains + " " + audio_effects.effect_uuid + " " + b);
                }
            });
        };
        binding.effectPercent.setOnSeekBarChangeListener(
                new SeekBar.OnSeekBarChangeListener() {
                    @Override
                    public void onProgressChanged(SeekBar seekBar, int i, boolean b) {
                        Log.d(TAG, "effect_percent  onProgressChanged: " + i + " " + b);
                        if (b && audio_effects.effect_uuid != null) {
                            audio_effects.changeEffectPercent(audio_effects.effect_uuid, (float) (i / 101.0));
                            if (root.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK))
                                Log.e(TAG, "performHapticFeedback success at CLOCK_TICK");
                            else {
                                Log.e(TAG, "performHapticFeedback failed at CLOCK_TICK");
                            }

                        }
                    }
                    @Override
                    public void onStartTrackingTouch(SeekBar seekBar) {}
                    @Override
                    public void onStopTrackingTouch(SeekBar seekBar) {}
                }
        );

        playbackChart = binding.playbackChart;
        doPlayback = binding.btnHome;
        lView =  binding.lviewHome;//        lView = root.findViewById(R.id.lview_home);

        doPlayback.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (activeThread != null){
                    activeThread._exit = true;
                    activeThread = null;
                }
                Log.d(TAG, "doPlayback setOnClickListener " + v.toString());
            }
        });
        initListView(lView);
        self = this;
        HomeFragment.activity = getActivity();
        return root;
    }

    @SuppressLint("SdCardPath")
    private void initListView(ListView lView) {
        lView.setDividerHeight(1);  //屏蔽掉listview的横线
        lView.setDivider(null);

        ArrayList<String> list = new ArrayList<>(
            Arrays.asList(new String[]{
                "/胆怯.m4a",
                "/Crush.mp3",
                "/跨过山海去表白.mp3",
                "/a-little-story.mp3",
                "/cai-qin-du-kou-30s.wav",
                "/scaner2.wav",
                "/scaner.wav"
        }));

        Log.d(TAG, "initListView at " + list);
        final ListAdapter listAdapter = new ListAdapter(this.getContext(), list);
        lView.setAdapter(listAdapter);
        lView.setOnItemClickListener(new AdapterView.OnItemClickListener() {
            @Override
            public void onItemClick(AdapterView<?> parent, View view, int position, long id) {
                listAdapter.setCurrentItem(position);
                listAdapter.notifyDataSetChanged();
                Log.d("CaseListAdapter", "onItemClick at " + position);
            }
        });
        lView.requestFocus();

        Utils.DrawPoints(playbackChart, new float[]{0.0f, 1.0f, 2.0f, 1.0f, 0.0f, -1.0f, -2.0f}, 6);
    }

    public void onPlaybackEvent(LinearLayout ll) {
        if (activeThread != null) activeThread._exit = true;
        activeThread = new AudioThread(ll);
        activeThread.start();
    }

    private class AudioThread extends Thread
    {
        private final String TAG = "XCX AudioThread: ";
        public boolean _exit = false;
        public ImageView img = null;
        public CheckBox cb = null;
        public TextView tv = null;
        public SeekBar sb = null;
        private AudioTracker track = null;

        @SuppressLint("SetTextI18n")
        public AudioThread(LinearLayout linearLayout) {
            img = (ImageView) linearLayout.getChildAt(0);

            cb = (CheckBox) linearLayout.getChildAt(2);
            cb.setEnabled(true);

            LinearLayout TS = (LinearLayout) linearLayout.getChildAt(1);
            {
                tv = (TextView) TS.getChildAt(0);
                sb = (SeekBar) TS.getChildAt(1);
                Log.d(TAG, "" + TS);
            }
            for (int i = 0; i < TS.getChildCount(); i++) {
                Log.d(TAG, "" + TS.getChildAt(i).toString());
            }

            track = new AudioTracker((String) tv.getText());
            track.start();

            setName( (String) tv.getText() );
        }

        @SuppressLint("SetTextI18n")
        @Override
        public void run() {
            super.run();
            while (!_exit) {
                if (!track.is_runing) safe_sleep(10);
                else {
                    track.write();
                    if(HomeFragment.active)
                        HomeFragment.activity.runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            sb.setProgress(100 * track.cur_offset / (track.all_offset + 1));
                            Utils.DrawPoints(HomeFragment.self.playbackChart, new float[]{0.0f, 1.0f, 2.0f, 1.0f, 0.0f, -1.0f, -2.0f}, 6);
                        }
                    });
                }
            }
            track.stop();
            getActivity().runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    sb.setProgress( 0 );
                }
            });
        }

    }

    @Override
    public void onResume() {
        super.onResume();
        HomeFragment.active = true;
        HomeFragment.activity = this.getActivity();
        Log.d(TAG, "onResume to DashboardFragment");
    }
    @Override
    public void onPause() {
        super.onPause();
        HomeFragment.active = false;
        Log.d(TAG, "DashboardFragment leaved");
    }
    @Override
    public void onDestroyView() {
        super.onDestroyView();
        binding = null;
    }
}