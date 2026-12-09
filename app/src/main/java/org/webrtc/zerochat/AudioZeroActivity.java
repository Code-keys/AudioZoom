/*
 *  Copyright (c) 2013 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

package org.webrtc.zerochat;

import android.Manifest;
import android.app.Activity;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

/**
 * Single-screen audio-only VoE loopback demo. Default configuration is
 * 127.0.0.1 UDP loopback on port 11113 (see strings.xml).
 */
public class AudioZeroActivity extends Activity
        implements AudioEngine.StatusListener {
    private static final int REQ_RECORD_AUDIO = 1;

    private AudioEngine engine;
    private NativeWebRtcContextRegistry contextRegistry;
    private TextView tvStatus;
    private Button btStartStopCall;
    private Spinner spCodec;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        setVolumeControlStream(android.media.AudioManager.STREAM_VOICE_CALL);

        contextRegistry = new NativeWebRtcContextRegistry();
        contextRegistry.register(this);

        engine = new AudioEngine(this);
        engine.setStatusListener(this);

        tvStatus = findViewById(R.id.tvStatus);
        btStartStopCall = findViewById(R.id.btStartStopCall);
        spCodec = findViewById(R.id.spAudioCodecType);

        final EditText etRemoteIp = findViewById(R.id.etRemoteIp);
        final EditText etATxPort = findViewById(R.id.etATxPort);
        final EditText etARxPort = findViewById(R.id.etARxPort);
        final CheckBox cbAecm = findViewById(R.id.cbAecm);
        final CheckBox cbVad = findViewById(R.id.cbVAD);
        final CheckBox cbNs = findViewById(R.id.cbNoiseSuppression);
        final CheckBox cbAgc = findViewById(R.id.cbAutoGainControl);
        final CheckBox cbSpeaker = findViewById(R.id.cbSpeaker);
        final CheckBox cbRtpDump = findViewById(R.id.cbAudioRTPDump);

        // Codec spinner.
        ArrayAdapter<String> codecAdapter = new ArrayAdapter<String>(
                this, android.R.layout.simple_spinner_item,
                engine.audioCodecsAsString());
        codecAdapter.setDropDownViewResource(
                android.R.layout.simple_spinner_dropdown_item);
        spCodec.setAdapter(codecAdapter);
        spCodec.setSelection(engine.getIsacIndex());

        // Defaults match media_demo: loopback 127.0.0.1, port 11113, APM off.
        engine.setRemoteIp(etRemoteIp.getText().toString());
        engine.setAudioTxPort(parseInt(etATxPort));
        engine.setAudioRxPort(parseInt(etARxPort));
        engine.setAudioCodec(spCodec.getSelectedItemPosition());
        engine.setEc(cbAecm.isChecked());
        engine.setVad(cbVad.isChecked());
        engine.setNs(cbNs.isChecked());
        engine.setAgc(cbAgc.isChecked());
        engine.setSpeaker(cbSpeaker.isChecked());

        spCodec.setOnItemSelectedListener(new android.widget.AdapterView
                .OnItemSelectedListener() {
            @Override
            public void onItemSelected(android.widget.AdapterView<?> parent,
                                       View view, int position, long id) {
                engine.setAudioCodec(position);
            }

            @Override
            public void onNothingSelected(android.widget.AdapterView<?> parent) {}
        });

        cbAecm.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setEc(isChecked));
        cbVad.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setVad(isChecked));
        cbNs.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setNs(isChecked));
        cbAgc.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setAgc(isChecked));
        cbSpeaker.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setSpeaker(isChecked));
        cbRtpDump.setOnCheckedChangeListener(
                (button, isChecked) -> engine.setIncomingAudioRtpDump(isChecked));

        btStartStopCall.setOnClickListener(v -> {
            if (engine.isRunning()) {
                engine.stop();
                btStartStopCall.setText(R.string.start_call);
                return;
            }
            engine.setRemoteIp(etRemoteIp.getText().toString());
            engine.setAudioTxPort(parseInt(etATxPort));
            engine.setAudioRxPort(parseInt(etARxPort));
            try {
                engine.start();
                btStartStopCall.setText(R.string.stop_call);
            } catch (IllegalStateException e) {
                Toast.makeText(this, e.getMessage(), Toast.LENGTH_LONG).show();
            }
        });

        // Runtime permission (Android 6.0+): only RECORD_AUDIO needs a prompt.
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) {
            onStatus(getString(R.string.need_record_audio));
            requestPermissions(
                    new String[] {Manifest.permission.RECORD_AUDIO}, REQ_RECORD_AUDIO);
        } else {
            btStartStopCall.setEnabled(true);
        }

        // Runtime permission
        if (checkSelfPermission(Manifest.permission.INTERNET) != PackageManager.PERMISSION_GRANTED) {
            onStatus("INTERNET checkSelfPermission ERR");
        } else {
            // ZeroTierOne.Setup(getBaseContext().getCacheDir().toString());
            onStatus("INTERNET  " + ZeroTierOne.ip);
        }
        // ((EditText) findViewById(R.id.title_accent)).setText("IP:"+ZeroTierOne.ip);
        _ins = this;
    }

    public static AudioZeroActivity _ins = null;
    public static boolean AgentAction(String key, String v){
        switch (key){
            case "Switch": {
                return _ins.btStartStopCall.callOnClick();
            }
        }
        return false;
    };

    @Override
    public void onRequestPermissionsResult(
            int requestCode, String[] permissions, int[] grantResults) {
        if (requestCode != REQ_RECORD_AUDIO) {
            return;
        }
        if (grantResults.length > 0
                && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
            btStartStopCall.setEnabled(true);
            onStatus("RECORD_AUDIO granted");
        } else {
            onStatus("RECORD_AUDIO denied — cannot start a call");
        }
    }

    @Override
    public void onStatus(final String message) {
        runOnUiThread(() -> {
            if (tvStatus != null) {
                tvStatus.setText(message);
            }
        });
    }

    @Override
    protected void onDestroy() {
        if (engine != null) {
            engine.dispose();
            engine = null;
        }
        if (contextRegistry != null) {
            contextRegistry.unRegister();
            contextRegistry = null;
        }
        super.onDestroy();
    }

    @Override
    public void onBackPressed() {
        // Avoid leaving a call running in the background.
        if (engine != null && engine.isRunning()) {
            engine.stop();
            btStartStopCall.setText(R.string.start_call);
            return;
        }
        super.onBackPressed();
    }

    private static int parseInt(EditText et) {
        try {
            return Integer.parseInt(et.getText().toString().trim());
        } catch (NumberFormatException e) {
            throw new IllegalStateException("Bad port: " + et.getText());
        }
    }
}
