
def detect_zero_padding_signal(audio: np.ndarray, sr: int = 16000, threshold: float = -60.) -> Dict:
    import math

    if np.max( audio ) < 1e-3:

        return None

    # Calculate silence segment lengths
    _labels_class = []
    _lengths = []
    _length = 0
    if DEBUG: print( "detect_zero_padding_signal\n", "=" * 70 )

    # ***************** mute zero detect
    windows_size = 1 * sr // 1000

    maxx = np.max( np.abs(audio) )
    minmin = min(maxx / 1000, 1e-5) # 20 * math.log10( maxx / 1000 ) = -60dBFS
    maxmax = max(maxx / 100,  4e-5) # 20 * math.log10( maxx / 10 ) = -40dBFS

    # ***************** POP detect
    pop_aware = 3e-3 # 50dBFS

    audio_dy = np.zeros_like(audio)
    audio_dy[1:] = audio[1:] - audio[0:-1]

    audio_ddy = np.zeros_like(audio)
    audio_ddy[1:-1] = audio[2:] - 2 * audio[1:-1] + audio[:-2]

    # ****************** cut off detect
    cutoff_arrs = []
    cutoff_start = 0
    cutoff_length = 0
    cutoff_vaule = 100
    cutoff_prev = 0.0

    down_conf = 0.6
    # ****************** Down detect

    if DEBUG: print( "maxx: ", maxx, "minmin: ", minmin, "maxmax: ", maxmax, "windows_size: ", windows_size )

    for idx, point in enumerate( audio ):
        ####### For Cutff Scenes #######
        if point == cutoff_vaule and abs(point) > maxx / 10 and abs(cutoff_prev-point) > pop_aware:
            cutoff_length += 1
        else:
            if cutoff_length > 4:
                cutoff_arrs.append(
                    (cutoff_start / (sr*1.0), idx / (sr*1.0), idx-cutoff_start)
                )
                if DEBUG: print("\t[🕐] Found CutOFF:  ", cutoff_start/sr, "~" , idx/sr, cutoff_length,
                      cutoff_vaule, 20 * math.log10( abs(cutoff_vaule) ) if cutoff_vaule else cutoff_vaule)
                _labels_class.append(
                    {"start": (cutoff_start) / (sr*1.0), "end": (idx) / (sr*1.0), "label": "CutOFF" }
                )
            cutoff_prev = cutoff_vaule
            cutoff_vaule = point
            cutoff_start = idx
            cutoff_length = 0

        ####### For Mute Zero Scenes #######
        if idx < 3 or idx > len(audio) - 3: continue

        abs_audio = np.abs(audio[idx - 2: idx + 3]) # -2 -1 0 1 2

        if np.max( abs_audio ) < pop_aware:  continue  # -50 DBFS

        if abs( audio[idx] ) < minmin:
            if abs_audio[3] < minmin and abs_audio[4] < minmin          and abs_audio[1] > maxmax:
                if DEBUG: print("\t[🕐] Found Zeros1:  JumpDB=",  20 * math.log10( abs_audio[ 1 ] ), _length, "ts", idx/sr)
                _lengths.append( "M1" )
                _labels_class.append(
                    {"start": (idx-2) / (sr*1.0), "end": (idx+2) / (sr*1.0), "label": "M1" }
                )

            elif abs_audio[0] < minmin and abs_audio[1] < minmin        and abs_audio[3] > maxmax:
                if DEBUG: print("\t[🕐] Found Zeros2:  JumpDB=",  20 * math.log10( abs_audio[ 3 ] ), _length, "ts",  idx/sr)
                _lengths.append( "M2" )
                _labels_class.append(
                    {"start": (idx-2) / (sr*1.0), "end": (idx+2) / (sr*1.0), "label": "M2" }
                )
            else:
                continue

            if idx > windows_size and idx < len(audio) - windows_size:

                lefts =  audio[ idx - windows_size: idx ]
                rights = audio[ idx: idx + windows_size ]
                lefts = np.mean( np.abs(lefts))
                rights = np.mean(np.abs(rights))

                if (lefts > maxmax and rights < minmin):
                    if DEBUG: print("\t[🕐] Found Longtime Zeros: in =",  20 * math.log10( lefts.max() ), rights, "at",  idx/sr)
                    _lengths.append( "L1" )
                    # _labels_class.append(
                    #     {"start": (idx-2) / (sr*1.0), "end": (idx+2) / (sr*1.0), "label": "L1" }
                    # )
                elif (lefts < minmin and rights > maxmax):
                    if DEBUG: print("\t[🕐] Found Longtime Zeros: out=",  20 * math.log10( rights.max() ), "at",  idx/sr)
                    _lengths.append( "L2" )
                    # _labels_class.append(
                    #     {"start": (idx-2) / (sr*1.0), "end": (idx+2) / (sr*1.0), "label": "L2" }
                    # )
        else:
            ##########################      稳态+杂音非稳态     ######################################
            if abs( audio_dy[idx] ) < maxmax or abs( audio_dy[ idx-1 ] ) < maxmax:  continue

            sigma3Iy = False
            sigma3Idy = False
            sigma3Iddy = False

            if idx > windows_size and idx < len(audio) - windows_size:

                ####################################################################################
                piece_y     = audio[ idx - windows_size: idx + windows_size ]

                if  np.max( np.abs( piece_y) ) < maxmax: continue

                std , mean  = np.std(piece_y) , np.mean(piece_y)
                maxy, miny  = np.max(piece_y), np.min(piece_y)
                if  audio[idx] > mean + 5 * std or audio[idx] < mean - 5 * std:    sigma3Iy = True

                if sigma3Iy: print("\tChecking POP3: piece_y ",  idx/sr, audio[idx], mean, "土", std, sigma3Iy )

                ####################################################################################
                piece_dy  = audio_dy [ idx - windows_size: idx + windows_size ]
                stdy , meany  = np.std(piece_dy), np.mean(piece_dy)
                maxdy, mindy  = np.max(piece_dy), np.min(piece_dy)

                if  audio_dy[ idx ] < meany - 4 * stdy or audio_dy[ idx ] > meany + 4 * stdy:    sigma3Idy = True

                if not sigma3Idy or abs(meany) > abs(mean) / 4 : continue  # 稳态，变化不大， dy 都比较小

                if sigma3Idy:
                    if not sigma3Iy: print("\tChecking POP3: piece_y ",  idx/sr, audio[idx], mean, "土", std, sigma3Iy )
                    print("\t\tChecking POP3: audio_dy ",  idx/sr, audio_dy[ idx ], meany, "土", stdy, f"稳={abs(meany)<(abs(mean)/4)}", sigma3Idy)

                ####################################################################################
                piece_ddy = audio_ddy[ idx - windows_size: idx + windows_size ]
                stdyy, meanyy = np.std(piece_ddy), np.mean(piece_ddy)

                if audio_ddy[idx] > meanyy + 3 * stdyy or audio_ddy[idx] < meanyy - 3 * stdyy:     sigma3Iddy = True

                if DEBUG: print("\t\t\tChecking POP3: audio_ddy ",  idx/sr, audio_ddy[ idx ], meanyy, "土", stdyy, sigma3Iddy)

                if sigma3Iy + sigma3Idy + sigma3Iddy >= 2:
                    print("\t\t\t\t[🕐] Found POP3: sigma3I",  idx/sr, sigma3Iy, sigma3Idy, sigma3Iddy)
                    _lengths.append( "P1" )
                    _labels_class.append(
                        {"start": (idx-8) / (sr*1.0), "end": (idx+8) / (sr*1.0), "label": "P1" }
                    )

    if cutoff_length > 2:
        cutoff_arrs.append(
            (cutoff_start / (sr*1.0), idx / (sr*1.0), idx-cutoff_start)
        )
        if DEBUG: print("\t[🕐] Found CutOFF:  ", cutoff_start/sr, "~" , idx/sr, cutoff_length,
                cutoff_vaule, 20 * math.log10( abs(cutoff_vaule) ) if cutoff_vaule else cutoff_vaule)
        _labels_class.append(
            {"start": (cutoff_start) / (sr*1.0), "end": (idx) / (sr*1.0), "label": "CutOFF" }
        )

    if _lengths:
        info = {
            'M1_nums': _lengths.count("M1"),
            'M2_nums': _lengths.count("M2"),
            'L1_nums': _lengths.count("L1"),
            'L2_nums': _lengths.count("L2"),
            'P1_nums': _lengths.count("P1"),

            "uniq_labels": set(_lengths),

            "nums_count": len(_lengths),
            "labels_dur": _labels_class
        }
        # if DEBUG: print("\t", audio.__len__() / (sr*1.0), info)
        if DEBUG: print(info["uniq_labels"], "\n", "="*70,"\n")

        return info
    else:
        if DEBUG: print("\n", "="*70,"\n")
        return {
            'is_zero_padding': False,
            'max_silence': 0,
            'avg_silence': 0,
            'silence_ratio': 0,
            "labels_dur": _labels_class
        }


