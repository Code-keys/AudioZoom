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

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.File;

/**
 * Audio-only orchestrator, slimmed from the media_demo MediaEngine: drives the
 * VoE voice engine over a raw UDP channel (default loopback). No video.
 */
public class AudioEngine {
	private static final String TAG = "AudioEngine";

	private final Context context;
	private final VoiceEngine voe;
	private final int audioChannel;

	private boolean voeRunning;
	private String remoteIp;
	private int audioTxPort;
	private int audioRxPort;
	private int audioCodecIndex;

	private boolean enableAgc;
	private boolean enableNs;
	private boolean enableAecm;
	private boolean enableVad;
	private boolean speakerEnabled;
	private boolean headsetPluggedIn;
	private boolean audioRtpDump;

	private final BroadcastReceiver headsetListener;

	/** Returns 0 on success or a negative VoE error code. */
	public interface StatusListener {
		void onStatus(String message);
	}

	private StatusListener statusListener;

	public void setStatusListener(StatusListener listener) {
		statusListener = listener;
	}

	private void report(String message) {
		Log.i(TAG, message);
		if (statusListener != null) {
			statusListener.onStatus(message);
		}
	}

	public AudioEngine(Context context) {
		this.context = context;
		voe = new VoiceEngine();
		check(voe.init() == 0, "Failed voe Init");
		audioChannel = voe.createChannel();
		check(audioChannel >= 0, "Failed voe CreateChannel");
		check(voe.setSpeakerVolume(204) == 0, "Failed setSpeakerVolume");
		check(voe.setAecmMode(VoiceEngine.AecmModes.SPEAKERPHONE, false) == 0,
				"VoE set Aecm speakerphone mode failed");

		// Listen to headset being plugged in/out.
		IntentFilter receiverFilter = new IntentFilter(Intent.ACTION_HEADSET_PLUG);
		headsetListener = new BroadcastReceiver() {
			@Override
			public void onReceive(Context context, Intent intent) {
				if (intent.getAction().equals(Intent.ACTION_HEADSET_PLUG)) {
					headsetPluggedIn = intent.getIntExtra("state", 0) == 1;
					updateAudioOutput();
				}
			}
		};
		context.registerReceiver(headsetListener, receiverFilter);
		report("AudioEngine initialized, channel " + audioChannel);
	}

	public void dispose() {
		stop();
		context.unregisterReceiver(headsetListener);
		check(voe.deleteChannel(audioChannel) == 0, "VoE delete channel failed");
		voe.dispose();
		report("AudioEngine disposed");
	}

	public void start() {
		check(!voeRunning, "VoE already started");
		check(remoteIp != null, "remoteIp must be set before start");
		check(voe.startListen(audioChannel) == 0, "Failed StartListen");
		check(voe.startPlayout(audioChannel) == 0, "VoE start playout failed");
		check(voe.startSend(audioChannel) == 0, "VoE start send failed");
		voeRunning = true;
		report("Call started -> " + remoteIp + " tx/rx " + audioTxPort + "/" + audioRxPort);
		updateVadMonitor();
	}

	public void stop() {
		if (!voeRunning) {
			return;
		}
		check(voe.stopSend(audioChannel) == 0, "VoE stop send failed");
		check(voe.stopPlayout(audioChannel) == 0, "VoE stop playout failed");
		check(voe.stopListen(audioChannel) == 0, "VoE stop listen failed");
		voeRunning = false;
		report("Call stopped");
		updateVadMonitor();
	}

	public boolean isRunning() {
		return voeRunning;
	}

	public void setRemoteIp(String ip) {
		remoteIp = ip;
	}

	public String remoteIp() {
		return remoteIp;
	}

	public void setAudioTxPort(int port) {
		audioTxPort = port;
		check(remoteIp != null,
				"remoteIP must have been set before setting audio send port");
		check(voe.setSendDestination(audioChannel, audioTxPort, remoteIp) == 0,
				"VoE set send destination failed");
	}

	public int audioTxPort() {
		return audioTxPort;
	}

	public void setAudioRxPort(int port) {
		check(voe.setLocalReceiver(audioChannel, port) == 0,
				"Failed setLocalReceiver");
		audioRxPort = port;
	}

	public int audioRxPort() {
		return audioRxPort;
	}

	public int audioCodecIndex() {
		return audioCodecIndex;
	}

	public void setAudioCodec(int codecNumber) {
		audioCodecIndex = codecNumber;
		CodecInst codec = voe.getCodec(codecNumber);
		check(voe.setSendCodec(audioChannel, codec) == 0, "Failed setSendCodec");
		report("Send codec set to " + codec.name());
		codec.dispose();
	}

	public String[] audioCodecsAsString() {
		String[] retVal = new String[voe.numOfCodecs()];
		for (int i = 0; i < voe.numOfCodecs(); ++i) {
			CodecInst codec = voe.getCodec(i);
			retVal[i] = codec.name() + " (" + codec.plFrequency() + " Hz)";
			codec.dispose();
		}
		return retVal;
	}

	public int getIsacIndex() {
		for (int i = 0; i < voe.numOfCodecs(); ++i) {
			CodecInst codec = voe.getCodec(i);
			boolean isIsac = codec.name().contains("ISAC");
			codec.dispose();
			if (isIsac) {
				return i;
			}
		}
		return 0;
	}

	public boolean agcEnabled() {
		return enableAgc;
	}

	public void setAgc(boolean enable) {
		enableAgc = enable;
		VoiceEngine.AgcConfig agcConfig = new VoiceEngine.AgcConfig(3, 9, true);
		check(voe.setAgcConfig(agcConfig) == 0, "VoE set AGC Config failed");
		check(voe.setAgcStatus(enableAgc, VoiceEngine.AgcModes.FIXED_DIGITAL) == 0,
				"VoE set AGC Status failed");
	}

	public boolean nsEnabled() {
		return enableNs;
	}

	public void setNs(boolean enable) {
		enableNs = enable;
		check(voe.setNsStatus(enableNs,
						VoiceEngine.NsModes.MODERATE_SUPPRESSION) == 0,
				"VoE set NS Status failed");
	}

	public boolean aecmEnabled() {
		return enableAecm;
	}

	public void setEc(boolean enable) {
		enableAecm = enable;
		check(voe.setEcStatus(enable, VoiceEngine.EcModes.AECM) == 0,
				"voe setEcStatus");
	}

	public boolean vadEnabled() {
		return enableVad;
	}

	public void setVad(boolean enable) {
		enableVad = enable;
		check(voe.setVadStatus(
						audioChannel, enableVad, VoiceEngine.VadModes.CONVENTIONAL) == 0,
				"VoE set VAD Status failed");
		report("VAD " + (enableVad ? "on (DTX)" : "off"));
		updateVadMonitor();
	}

	/** Live VAD decision for the frames being sent: 1 = voice, 0 = silence/CNG,
	 *  negative on error. Only meaningful while a call is running. */
	public int voiceActivity() {
		return voe.voiceActivity(audioChannel);
	}

	private static final long VAD_POLL_INTERVAL_MS = 500;

	private final Handler vadPollHandler = new Handler(Looper.getMainLooper());
	private int lastVoiceActivity = -1;
	private final Runnable vadPoller = new Runnable() {
		@Override
		public void run() {
			if (!voeRunning || !enableVad) {
				return;
			}
			int activity = voiceActivity();
			if (activity != lastVoiceActivity && activity >= 0) {
				lastVoiceActivity = activity;
				report("VAD activity: " + (activity == 1 ? "voice" : "silence"));
			}
			vadPollHandler.postDelayed(this, VAD_POLL_INTERVAL_MS);
		}
	};

	private void updateVadMonitor() {
		vadPollHandler.removeCallbacks(vadPoller);
		lastVoiceActivity = -1;
		if (voeRunning && enableVad) {
			vadPollHandler.post(vadPoller);
		}
	}

	public boolean speakerEnabled() {
		return speakerEnabled;
	}

	public void setSpeaker(boolean enable) {
		speakerEnabled = enable;
		updateAudioOutput();
	}

	public boolean audioRtpDump() {
		return audioRtpDump;
	}

	public void setIncomingAudioRtpDump(boolean enable) {
		audioRtpDump = enable;
		if (!enable) {
			check(voe.stopRtpDump(audioChannel,
							VoiceEngine.RtpDirections.INCOMING) == 0,
					"voe stopping rtp dump");
			return;
		}
		File dir = context.getExternalFilesDir(null);
		if (dir == null) {
			dir = context.getFilesDir();
		}
		String path = dir + String.format("/voe_%d.rtp", System.currentTimeMillis());
		check(voe.startRtpDump(audioChannel, path,
						VoiceEngine.RtpDirections.INCOMING) == 0,
				"voe starting rtp dump");
		report("RTP dump -> " + path);
	}

	private void updateAudioOutput() {
		boolean useSpeaker = !headsetPluggedIn && speakerEnabled;
		check(voe.setLoudspeakerStatus(useSpeaker) == 0,
				"Failed updating loudspeaker");
		report("Audio output: " + (useSpeaker ? "speaker" : "earpiece/headset"));
	}

	private void check(boolean condition, String message) {
		if (!condition) {
			report("ERROR: " + message);
			throw new IllegalStateException(message);
		}
	}
}
