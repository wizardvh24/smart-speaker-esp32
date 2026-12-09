80) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (556690) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (556690) VOICE: -> Câu đáp: "Dạ" (357 ms)
I (556690) VOICE: Chờ server kết thúc phiên cũ trước khi mở phiên mới...
I (556890) vika_be: <- session_end (status=cancelled)
I (556890) vika_be: Luot ket thuc, status=cancelled
I (556890) vika_be: SRAM thap nhat trong luot: 26 KB
I (556900) vika_be: -> session_start (session_id=77ed49d1-baaf-41bc-9f4c-7feb50caa5f7, wake_score=0.789, pre_roll=4800)
I (557130) vika_be: <- session_ready
I (557200) DISPATCHER: Uplink live frames UNMUTED
I (557200) VOICE: -> Mic mở, đang nghe câu hỏi...
I (557880) VOICE: Streaming: 31 KB sent (1.0s audio), RMS: 190.9
I (558640) MAIN: [KWS] frame=26850 vad=1 rms=0.16731 score=0.0000 max_score=0.8164 hits=0 cd=0 nn=6.31ms
I (559640) MAIN: [KWS] frame=26900 vad=1 rms=0.00713 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.42ms
I (559740) VOICE: Streaming: 64 KB sent (2.0s audio), RMS: 2141.3
I (559990) VOICE: Streaming: 96 KB sent (3.1s audio), RMS: 620.3
I (560650) MAIN: [KWS] frame=26950 vad=1 rms=0.00564 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.22ms
I (560960) VOICE: Streaming: 127 KB sent (4.1s audio), RMS: 331.7
I (561640) MAIN: [KWS] frame=27000 vad=1 rms=0.00313 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.21ms
I (561720) vika_be: <- input_stop (reason=silence)
I (561720) vika_be: Server yeu cau dung thu (reason=silence) - ket thuc ghi am
I (561720) DISPATCHER: Uplink disabled.
I (561740) VOICE: All audio frames drained and sent successfully!
I (561740) vika_be: -> input_end (final_seq=175, total_samples=77440, reason=silence)
I (561740) VOICE: ==================================================
I (561740) VOICE: Uplink hoàn tất: 154880 bytes (4.84 giây audio)
I (561750) MAIN: [KWS] het pha dang_thu: max_score=0.789 max_rms=0.1673
I (561750) VOICE: ==================================================
I (561760) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (561770) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (562300) vika_be: <- response_start (id=6d79e767-7821-4219-a57a-06d5f9d39cb9, kind=story, notice_samples=0)
I (562300) AUDIO_OUT: ==================================================
I (562310) AUDIO_OUT:    [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED
I (562310) AUDIO_OUT: ==================================================
I (562310) AUDIO_OUT: Hardware      : MAX98357A I2S TX Amplifier
I (562320) AUDIO_OUT: Format        : 16000 Hz, Mono (Duplicated Both Slots), S16LE
I (562330) AUDIO_OUT: Volume        : 10%
I (562330) AUDIO_OUT: Jitter Buffer : 20 KB (Pre-buffer threshold: 9600 bytes)
I (562340) AUDIO_OUT: Expected bytes: Stream mode
I (562340) AUDIO_OUT: Streaming audio to speaker in real-time...
I (562350) AUDIO_OUT: ==================================================
I (562320) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0037
I (562510) AUDIO_OUT: Pre-buffer ready (10240 bytes). Starting smooth I2S playback!
I (562640) MAIN: [KWS] frame=27050 vad=1 rms=0.00465 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (563510) AUDIO_OUT: [Speaker Playing] 50 frames (31 KB), RMS: 2846.2, Speed: 25.8 KB/s
I (563640) MAIN: [KWS] frame=27100 vad=1 rms=0.00776 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (564510) AUDIO_OUT: [Speaker Playing] 100 frames (62 KB), RMS: 1080.6, Speed: 28.3 KB/s
I (564640) MAIN: [KWS] frame=27150 vad=1 rms=0.00314 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (565510) AUDIO_OUT: [Speaker Playing] 150 frames (93 KB), RMS: 2970.9, Speed: 29.2 KB/s
I (565640) MAIN: [KWS] frame=27200 vad=1 rms=0.00791 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.41ms
I (565850) vika_ctl: <- catalogue_request (periodic)
I (566040) gw_bridge: Da noi broker gateway A4F4C20B7740 (mqtt://192.168.88.53:1883)
I (566050) gw_bridge: -> [A4F4C20B7740] multipleGateway/speakerRequest {"bridgeId":"288485655DFC-1795158823656-5","sourceGateway":"288485655DFC","targetGateway":"A4F4C20B7740","hopCount":0,"payload":{"command":"listDevice","requestID":"a7c6b841-8932-48a5-96f5-ebb84003283e"}}
I (566510) AUDIO_OUT: [Speaker Playing] 200 frames (125 KB), RMS: 3295.3, Speed: 29.7 KB/s
I (566640) MAIN: [KWS] frame=27250 vad=1 rms=0.00375 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.16ms
I (567510) AUDIO_OUT: [Speaker Playing] 250 frames (156 KB), RMS: 3854.5, Speed: 30.0 KB/s
I (567640) MAIN: [KWS] frame=27300 vad=1 rms=0.00753 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.56ms
I (568510) AUDIO_OUT: [Speaker Playing] 300 frames (187 KB), RMS: 1825.4, Speed: 30.2 KB/s
I (568650) MAIN: [KWS] frame=27350 vad=1 rms=0.08338 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.44ms
W (569060) gw_bridge: Gateway A4F4C20B7740 khong tra listDevice trong 2999 ms
W (569060) vika_ctl: Gateway A4F4C20B7740 khong cap nhat duoc - giu 0 dich cu
W (569060) vika_ctl: Gateway A4F4C20B774F khong cap nhat duoc - giu 4 dich cu
I (569070) vika_ctl: Danh muc: 0/2 gateway tra loi, 4 dich
W (569070) vika_ctl: -> catalogue_error discovery_failed
W (569170) vika_ctl: <- catalogue_ack TU CHOI: catalogue_scan_failed
I (569510) AUDIO_OUT: [Speaker Playing] 350 frames (218 KB), RMS: 2555.0, Speed: 30.3 KB/s
I (569650) MAIN: [KWS] frame=27400 vad=1 rms=0.00411 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.98ms
I (570510) AUDIO_OUT: [Speaker Playing] 400 frames (250 KB), RMS: 2852.8, Speed: 30.4 KB/s
I (570650) MAIN: [KWS] frame=27450 vad=1 rms=0.07996 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.65ms
I (571510) AUDIO_OUT: [Speaker Playing] 450 frames (281 KB), RMS: 3400.6, Speed: 30.5 KB/s
I (571640) MAIN: [KWS] frame=27500 vad=1 rms=0.01423 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.69ms
I (572510) AUDIO_OUT: [Speaker Playing] 500 frames (312 KB), RMS: 3080.3, Speed: 30.6 KB/s
I (572640) MAIN: [KWS] frame=27550 vad=1 rms=0.00352 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (573510) AUDIO_OUT: [Speaker Playing] 550 frames (343 KB), RMS: 2542.7, Speed: 30.7 KB/s
I (573640) MAIN: [KWS] frame=27600 vad=1 rms=0.00662 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (574510) AUDIO_OUT: [Speaker Playing] 600 frames (375 KB), RMS: 1691.5, Speed: 30.7 KB/s
I (574640) MAIN: [KWS] frame=27650 vad=1 rms=0.00577 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (575510) AUDIO_OUT: [Speaker Playing] 650 frames (406 KB), RMS: 2939.9, Speed: 30.7 KB/s
I (575640) MAIN: [KWS] frame=27700 vad=1 rms=0.00611 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (575940) AUDIO_OUT: [VOLUME ADJUSTED] Current Volume: 20% (Delta: +10%)
I (576510) AUDIO_OUT: [Speaker Playing] 700 frames (437 KB), RMS: 4241.1, Speed: 30.8 KB/s
I (576640) MAIN: [KWS] frame=27750 vad=1 rms=0.00442 score=0.0000 max_score=0.0547 hits=0 cd=0 nn=6.26ms
I (577510) AUDIO_OUT: [Speaker Playing] 750 frames (468 KB), RMS: 4295.8, Speed: 30.8 KB/s
I (577640) MAIN: [KWS] frame=27800 vad=1 rms=0.09046 score=0.0000 max_score=0.0078 hits=0 cd=0 nn=6.32ms
I (578510) AUDIO_OUT: [Speaker Playing] 800 frames (500 KB), RMS: 2744.1, Speed: 30.8 KB/s
I (578640) MAIN: [KWS] frame=27850 vad=1 rms=0.00347 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.37ms
I (579510) AUDIO_OUT: [Speaker Playing] 850 frames (531 KB), RMS: 2511.1, Speed: 30.9 KB/s
I (579640) MAIN: [KWS] frame=27900 vad=1 rms=0.00321 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.29ms
I (580510) AUDIO_OUT: [Speaker Playing] 900 frames (562 KB), RMS: 2436.7, Speed: 30.9 KB/s
I (580640) MAIN: [KWS] frame=27950 vad=0 rms=0.00245 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (581510) AUDIO_OUT: [Speaker Playing] 950 frames (593 KB), RMS: 3990.4, Speed: 30.9 KB/s
I (581640) MAIN: [KWS] frame=28000 vad=1 rms=0.10951 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (582510) AUDIO_OUT: [Speaker Playing] 1000 frames (625 KB), RMS: 3241.1, Speed: 30.9 KB/s
I (582640) MAIN: [KWS] frame=28050 vad=1 rms=0.11262 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (582840) MAIN: [KWS-SPIKE] frame=28060 score=0.1133 hits=0 rms=0.06479
I (583510) AUDIO_OUT: [Speaker Playing] 1050 frames (656 KB), RMS: 3470.3, Speed: 30.9 KB/s
I (583640) MAIN: [KWS] frame=28100 vad=1 rms=0.00669 score=0.0000 max_score=0.1133 hits=0 cd=0 nn=6.29ms
I (584510) AUDIO_OUT: [Speaker Playing] 1100 frames (687 KB), RMS: 3566.1, Speed: 31.0 KB/s
I (584640) MAIN: [KWS] frame=28150 vad=1 rms=0.02272 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (585510) AUDIO_OUT: [Speaker Playing] 1150 frames (718 KB), RMS: 2942.2, Speed: 31.0 KB/s
I (585640) MAIN: [KWS] frame=28200 vad=1 rms=0.43240 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.37ms
I (586100) MAIN: [BARGE-IN] co the dang goi (score=0.281, mic_tb=0.1445 > 0.0157) -> ha loa con 25%
I (586100) MAIN: [KWS-SPIKE] frame=28223 score=0.2812 hits=0 rms=0.00380
I (586510) AUDIO_OUT: [Speaker Playing] 1200 frames (750 KB), RMS: 2713.1, Speed: 31.0 KB/s
I (586650) MAIN: [KWS] frame=28250 vad=1 rms=0.00336 score=0.0000 max_score=0.2812 hits=0 cd=0 nn=8.05ms
I (587510) AUDIO_OUT: [Speaker Playing] 1250 frames (781 KB), RMS: 2061.7, Speed: 31.0 KB/s
I (587640) MAIN: [KWS] frame=28300 vad=1 rms=0.06687 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.08ms
I (588510) AUDIO_OUT: [Speaker Playing] 1300 frames (812 KB), RMS: 2788.5, Speed: 31.0 KB/s
I (588630) MAIN: [BARGE-IN] tra lai am luong loa
I (588640) MAIN: [KWS] frame=28350 vad=1 rms=0.00304 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (589510) AUDIO_OUT: [Speaker Playing] 1350 frames (843 KB), RMS: 3779.9, Speed: 31.0 KB/s
I (589640) MAIN: [KWS] frame=28400 vad=1 rms=0.20616 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (590510) AUDIO_OUT: [Speaker Playing] 1400 frames (875 KB), RMS: 2781.9, Speed: 31.0 KB/s
I (590640) MAIN: [KWS] frame=28450 vad=1 rms=0.00313 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.16ms
I (591510) AUDIO_OUT: [Speaker Playing] 1450 frames (906 KB), RMS: 1944.9, Speed: 31.0 KB/s
I (591640) MAIN: [KWS] frame=28500 vad=1 rms=0.04471 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (592510) AUDIO_OUT: [Speaker Playing] 1500 frames (937 KB), RMS: 3391.2, Speed: 31.0 KB/s
I (592650) MAIN: [KWS] frame=28550 vad=1 rms=0.00432 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.14ms
I (593510) AUDIO_OUT: [Speaker Playing] 1550 frames (968 KB), RMS: 3534.7, Speed: 31.0 KB/s
I (593640) MAIN: [KWS] frame=28600 vad=1 rms=0.00824 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.24ms
I (594510) AUDIO_OUT: [Speaker Playing] 1600 frames (1000 KB), RMS: 1782.6, Speed: 31.0 KB/s
I (594640) MAIN: [KWS] frame=28650 vad=1 rms=0.00313 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (595510) AUDIO_OUT: [Speaker Playing] 1650 frames (1031 KB), RMS: 5811.4, Speed: 31.1 KB/s
I (595640) MAIN: [KWS] frame=28700 vad=1 rms=0.12032 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.72ms
I (596510) AUDIO_OUT: [Speaker Playing] 1700 frames (1062 KB), RMS: 2576.4, Speed: 31.1 KB/s
I (596640) MAIN: [KWS] frame=28750 vad=0 rms=0.00283 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.58ms
I (597510) AUDIO_OUT: [Speaker Playing] 1750 frames (1093 KB), RMS: 4374.8, Speed: 31.1 KB/s
I (597640) MAIN: [KWS] frame=28800 vad=1 rms=0.30018 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.18ms
I (598200) MAIN: [BARGE-IN] co the dang goi (score=0.363, mic_tb=0.1541 > 0.0152) -> ha loa con 25%
I (598210) MAIN: [KWS-SPIKE] frame=28828 score=0.3633 hits=0 rms=0.02158
I (598220) MAIN: [KWS-SPIKE] frame=28829 score=0.1133 hits=0 rms=0.00975
I (598400) MAIN: [KWS-SPIKE] frame=28838 score=0.2812 hits=0 rms=0.01864
I (598430) MAIN: [KWS-SPIKE] frame=28839 score=0.5469 hits=1 rms=0.00648
I (598450) MAIN: [KWS-SPIKE] frame=28840 score=0.4531 hits=0 rms=0.00779
I (598460) MAIN: [KWS-SPIKE] frame=28841 score=0.1328 hits=0 rms=0.00551
I (598490) MAIN: [KWS-SPIKE] frame=28842 score=0.1133 hits=0 rms=0.00547
I (598510) AUDIO_OUT: [Speaker Playing] 1800 frames (1125 KB), RMS: 2108.6, Speed: 31.1 KB/s
I (598650) MAIN: [KWS] frame=28850 vad=1 rms=0.01553 score=0.0000 max_score=0.5469 hits=0 cd=0 nn=10.80ms
I (599510) AUDIO_OUT: [Speaker Playing] 1850 frames (1156 KB), RMS: 3414.8, Speed: 31.1 KB/s
I (599640) MAIN: [KWS] frame=28900 vad=0 rms=0.00283 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (600510) AUDIO_OUT: [Speaker Playing] 1900 frames (1187 KB), RMS: 2125.4, Speed: 31.1 KB/s
I (600650) MAIN: [KWS] frame=28950 vad=1 rms=0.00548 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.99ms
I (600700) MAIN: [BARGE-IN] tra lai am luong loa
I (601510) AUDIO_OUT: [Speaker Playing] 1950 frames (1218 KB), RMS: 2020.1, Speed: 31.1 KB/s
I (601640) MAIN: [KWS] frame=29000 vad=1 rms=0.26542 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (601780) MAIN: [KWS-SPIKE] frame=29007 score=0.1328 hits=0 rms=0.02621
I (601800) MAIN: [BARGE-IN] CHAP NHAN: score=0.844 mic_tb=0.1468 can>=0.0129 (c=0.69)
I (601810) MAIN: [KWS-SPIKE] frame=29008 score=0.8438 hits=1 rms=0.01954
I (601810) MAIN: **************************************************
I (601810) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.8438) <<<
I (601820) MAIN:   Timing: DSP=1.10ms, NN=7.04ms, Total=8.84ms
I (601830) MAIN: **************************************************
I (601830) VOICE: --------------------------------------------------
I (601840) VOICE: [TRIGGER] User Interaction Event received
I (601840) VOICE: -> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới
I (601850) vika_be: -> cancel (reason=barge_in)
I (601870) AUDIO_OUT: Playback ABORTED (barge-in) - jitter buffer flushed
I (601950) vika_be: <- session_end (status=cancelled)
I (601950) AUDIO_OUT: I2S TX channel disabled -> MAX98357A in silent hardware shutdown
I (601950) AUDIO_OUT: ==================================================
I (601950) AUDIO_OUT:    [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!
I (601960) AUDIO_OUT: ==================================================
I (601970) AUDIO_OUT: Total Frames Played   : 1968 frames
I (601970) AUDIO_OUT: Total Bytes Played    : 1259520 bytes (1230.00 KB)
I (601980) AUDIO_OUT: Audio Duration        : 39.36 seconds
I (601980) AUDIO_OUT: Transfer Duration     : 39.65 seconds
I (601990) AUDIO_OUT: Throughput            : 31.0 KB/s
I (601990) AUDIO_OUT: Average Signal RMS    : 2956.7 (Active Voice Sound)
I (602000) AUDIO_OUT: Hardware Status       : MAX98357A I2S TX Working Flawlessly
I (602010) AUDIO_OUT: ==================================================
I (601950) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (602020) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (601950) vika_be: Luot ket thuc, status=cancelled
I (602030) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (602040) VOICE: Chờ server kết thúc phiên cũ trước khi mở phiên mới...
I (602030) VOICE: -> Câu đáp: "Có em" (552 ms)
I (602030) vika_be: SRAM thap nhat trong luot: 24 KB
I (602060) vika_be: -> session_start (session_id=c8fcad3f-ceef-482b-8e77-e73ac7f7147b, wake_score=0.844, pre_roll=4800)
I (602130) vika_be: <- session_ready
I (602730) DISPATCHER: Uplink live frames UNMUTED
I (602730) VOICE: -> Mic mở, đang nghe câu hỏi...
I (602740) MAIN: [KWS] het pha dang_phat: max_score=0.844 max_rms=0.4598
I (602740) MAIN: [KWS-SPIKE] frame=29009 score=0.8867 hits=0 rms=0.06680
I (602750) MAIN: **************************************************
I (602750) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.8867) <<<
I (602760) MAIN:   Timing: DSP=1.13ms, NN=10.33ms, Total=12.19ms
I (602760) MAIN: **************************************************
I (602770) VOICE: --------------------------------------------------
I (602780) VOICE: [TRIGGER] User Interaction Event received
I (602780) VOICE: -> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới
I (602790) DISPATCHER: Uplink disabled.
I (602790) vika_be: -> cancel (reason=barge_in)
I (602800) VOICE: All audio frames drained and sent successfully!
I (602800) VOICE: ==================================================
I (602810) VOICE: Uplink hoàn tất: 11520 bytes (0.36 giây audio)
I (602810) VOICE: ==================================================
I (602820) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (602830) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (602840) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (602840) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (602850) vika_be: <- session_end (status=cancelled)
I (602850) VOICE: -> Câu đáp: "Vâng em đây" (825 ms)
I (602850) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (602860) vika_be: Luot ket thuc, status=cancelled
I (602860) VOICE: Chờ server kết thúc phiên cũ trước khi mở phiên mới...
I (602870) vika_be: SRAM thap nhat trong luot: 25 KB
I (602880) vika_be: -> session_start (session_id=51be6c38-a80e-4021-a4ff-815b671a0de6, wake_score=0.887, pre_roll=4800)
I (602980) vika_be: <- session_ready
I (603840) DISPATCHER: Uplink live frames UNMUTED
I (603840) VOICE: -> Mic mở, đang nghe câu hỏi...
I (604380) vika_ctl: SRAM: free 33 KB, min 26 KB, largest 21 KB
I (604540) VOICE: Streaming: 31 KB sent (1.0s audio), RMS: 1341.1
I (605150) vika_be: <- input_stop (reason=silence)
I (605150) vika_be: Server yeu cau dung thu (reason=silence) - ket thuc ghi am
I (605150) DISPATCHER: Uplink disabled.
I (605170) VOICE: All audio frames drained and sent successfully!
I (605170) vika_be: -> input_end (final_seq=58, total_samples=25600, reason=silence)
I (605170) VOICE: ==================================================
I (605170) VOICE: Uplink hoàn tất: 51200 bytes (1.60 giây audio)
I (605180) VOICE: ==================================================
I (605190) MAIN: [KWS] het pha dang_thu: max_score=0.887 max_rms=0.0668
I (605190) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (605200) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (605600) MAIN: [KWS] frame=29050 vad=1 rms=0.00326 score=0.0000 max_score=0.8867 hits=0 cd=0 nn=6.30ms
I (606610) MAIN: [KWS] frame=29100 vad=0 rms=0.00290 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.17ms
I (607600) MAIN: [KWS] frame=29150 vad=1 rms=0.00502 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (608480) vika_be: <- response_start (id=d5ee756b-3048-4dda-bdd7-c74b890337c8, kind=story, notice_samples=0)
I (608490) AUDIO_OUT: ==================================================
I (608490) AUDIO_OUT:    [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED
I (608500) AUDIO_OUT: ==================================================
I (608500) AUDIO_OUT: Hardware      : MAX98357A I2S TX Amplifier
I (608510) AUDIO_OUT: Format        : 16000 Hz, Mono (Duplicated Both Slots), S16LE
I (608520) AUDIO_OUT: Volume        : 20%
I (608520) AUDIO_OUT: Jitter Buffer : 20 KB (Pre-buffer threshold: 9600 bytes)
I (608530) AUDIO_OUT: Expected bytes: Stream mode
I (608530) AUDIO_OUT: Streaming audio to speaker in real-time...
E (608530) vika_be: Frame ra sai thu tu: cho seq=0, nhan seq=1
I (608520) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0076
I (608540) AUDIO_OUT: ==================================================
I (608610) MAIN: [KWS] frame=29200 vad=0 rms=0.00256 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.72ms
I (608670) AUDIO_OUT: Pre-buffer ready (10240 bytes). Starting smooth I2S playback!
I (609610) MAIN: [KWS] frame=29250 vad=1 rms=0.05270 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.05ms
I (609670) AUDIO_OUT: [Speaker Playing] 50 frames (31 KB), RMS: 4303.4, Speed: 26.5 KB/s
I (610610) MAIN: [KWS] frame=29300 vad=0 rms=0.00277 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.07ms
I (610670) AUDIO_OUT: [Speaker Playing] 100 frames (62 KB), RMS: 4040.1, Speed: 28.7 KB/s
I (611600) MAIN: [KWS] frame=29350 vad=1 rms=0.14114 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (611670) AUDIO_OUT: [Speaker Playing] 150 frames (93 KB), RMS: 3075.6, Speed: 29.5 KB/s
I (612610) MAIN: [KWS] frame=29400 vad=0 rms=0.00294 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=13.00ms
I (612670) AUDIO_OUT: [Speaker Playing] 200 frames (125 KB), RMS: 1498.3, Speed: 29.9 KB/s
I (613610) MAIN: [KWS] frame=29450 vad=1 rms=0.03613 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.57ms
I (613670) AUDIO_OUT: [Speaker Playing] 250 frames (156 KB), RMS: 3173.6, Speed: 30.2 KB/s
I (614610) MAIN: [KWS] frame=29500 vad=1 rms=0.00731 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=10.72ms
I (614670) AUDIO_OUT: [Speaker Playing] 300 frames (187 KB), RMS: 2199.1, Speed: 30.3 KB/s
I (614930) vika_be: <- response_end (total_samples=104800)
E (614930) vika_be: Nhan 103520 mau nhung response_end bao 104800
I (614930) AUDIO_OUT: Audio stream ended marked. Draining remaining jitter buffer to speaker...
I (615230) AUDIO_OUT: I2S TX channel disabled -> MAX98357A in silent hardware shutdown
I (615230) AUDIO_OUT: ==================================================
I (615230) AUDIO_OUT:    [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!
I (615240) AUDIO_OUT: ==================================================
I (615250) AUDIO_OUT: Total Frames Played   : 324 frames
I (615250) AUDIO_OUT: Total Bytes Played    : 207040 bytes (202.19 KB)
I (615260) AUDIO_OUT: Audio Duration        : 6.47 seconds
I (615260) AUDIO_OUT: Transfer Duration     : 6.74 seconds
I (615270) AUDIO_OUT: Throughput            : 30.0 KB/s
I (615270) AUDIO_OUT: Average Signal RMS    : 3108.9 (Active Voice Sound)
I (615280) AUDIO_OUT: Hardware Status       : MAX98357A I2S TX Working Flawlessly
I (615290) AUDIO_OUT: ==================================================
I (615250) MAIN: [KWS] het pha dang_phat: max_score=0.004 max_rms=0.2579
E (615300) vika_be: played_samples=103520 khac total_samples=104800 cua server
I (615310) vika_be: -> playback_complete (played_samples=103520)
E (615470) vika_be: <- error code=playback_mismatch fatal=1 msg=Invalid message
E (615470) vika_be: Loi fatal - ket thuc luot
I (615470) vika_be: SRAM thap nhat trong luot: 26 KB
I (615480) vika_be: <- session_end (status=failed)
I (615490) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0154
I (615490) vika_be: Luot ket thuc, status=failed
I (615600) MAIN: [KWS] frame=29550 vad=1 rms=0.00475 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (616600) MAIN: [KWS] frame=29600 vad=1 rms=0.00380 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (617600) MAIN: [KWS] frame=29650 vad=0 rms=0.00209 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (618600) MAIN: [KWS] frame=29700 vad=0 rms=0.00221 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (619600) MAIN: [KWS] frame=29750 vad=1 rms=0.00670 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.31ms
I (620600) MAIN: [KWS] frame=29800 vad=1 rms=0.01189 score=0.0312 max_score=0.0312 hits=0 cd=0 nn=6.28ms
I (620620) MAIN: [KWS-SPIKE] frame=29801 score=0.7891 hits=1 rms=0.00919
I (620640) MAIN: [KWS-SPIKE] frame=29802 score=0.7891 hits=0 rms=0.00623
I (620650) MAIN: **************************************************
I (620650) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.7891) <<<
I (620650) MAIN:   Timing: DSP=1.13ms, NN=6.64ms, Total=8.52ms
I (620660) MAIN: **************************************************
I (620660) VOICE: --------------------------------------------------
I (620670) VOICE: [TRIGGER] User Interaction Event received
I (620680) VOICE: -> Action: Starting new conversation session (Max 15s or Auto VAD stop).
I (620680) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (620690) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (620700) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (620700) VOICE: -> Câu đáp: "Em nghe" (595 ms)
I (620710) vika_be: -> session_start (session_id=49e3a420-f8c7-4dce-a313-fb11ccb7bc44, wake_score=0.789, pre_roll=4800)
I (620850) vika_be: <- session_ready
I (621450) DISPATCHER: Uplink live frames UNMUTED
I (621450) VOICE: -> Mic mở, đang nghe câu hỏi...
I (621460) MAIN: [KWS] het pha ranh: max_score=0.789 max_rms=0.4910
I (621460) MAIN: [KWS-SPIKE] frame=29803 score=0.5938 hits=0 rms=0.00758
I (622150) VOICE: Streaming: 31 KB sent (1.0s audio), RMS: 2187.5
I (622470) MAIN: [KWS-SPIKE] frame=29804 score=0.7891 hits=0 rms=0.23905
I (622480) MAIN: [KWS-SPIKE] frame=29805 score=0.4531 hits=0 rms=0.17135
I (622530) MAIN: [KWS-SPIKE] frame=29807 score=0.4531 hits=0 rms=0.01152
I (622550) MAIN: [KWS-SPIKE] frame=29808 score=0.5469 hits=0 rms=0.04231
I (622570) MAIN: [KWS-SPIKE] frame=29809 score=0.4531 hits=0 rms=0.09512
I (622590) MAIN: [KWS-SPIKE] frame=29810 score=0.4062 hits=0 rms=0.04846
I (622610) MAIN: [KWS-SPIKE] frame=29811 score=0.3633 hits=0 rms=0.13276
I (622650) MAIN: [KWS-SPIKE] frame=29813 score=0.4531 hits=0 rms=0.07459
I (622770) MAIN: [KWS-SPIKE] frame=29819 score=0.1133 hits=0 rms=0.01807
I (623140) VOICE: Streaming: 62 KB sent (2.0s audio), RMS: 2444.5
I (623390) MAIN: [KWS] frame=29850 vad=1 rms=0.00378 score=0.0000 max_score=0.7891 hits=0 cd=0 nn=8.56ms
I (623880) vika_be: <- input_stop (reason=silence)
I (623880) vika_be: Server yeu cau dung thu (reason=silence) - ket thuc ghi am
I (623880) DISPATCHER: Uplink disabled.
I (623900) VOICE: All audio frames drained and sent successfully!
I (623900) vika_be: -> input_end (final_seq=124, total_samples=43840, reason=silence)
I (623900) VOICE: ==================================================
I (623900) VOICE: Uplink hoàn tất: 87680 bytes (2.74 giây audio)
I (623910) MAIN: [KWS] het pha dang_thu: max_score=0.789 max_rms=0.2391
I (623910) VOICE: ==================================================
I (623920) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (623930) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (624380) MAIN: [KWS] frame=29900 vad=1 rms=0.00365 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (624550) vika_be: <- response_start (id=afc5c3c9-c26e-4baf-81dd-61e4347b4d92, kind=story, notice_samples=0)
I (624550) AUDIO_OUT: ==================================================
I (624560) AUDIO_OUT:    [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED
I (624560) AUDIO_OUT: ==================================================
I (624570) AUDIO_OUT: Hardware      : MAX98357A I2S TX Amplifier
I (624580) AUDIO_OUT: Format        : 16000 Hz, Mono (Duplicated Both Slots), S16LE
I (624580) AUDIO_OUT: Volume        : 20%
I (624590) AUDIO_OUT: Jitter Buffer : 20 KB (Pre-buffer threshold: 9600 bytes)
I (624590) AUDIO_OUT: Expected bytes: Stream mode
I (624600) AUDIO_OUT: Streaming audio to speaker in real-time...
I (624600) AUDIO_OUT: ==================================================
I (624580) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0086
I (624760) AUDIO_OUT: Pre-buffer ready (10240 bytes). Starting smooth I2S playback!
I (625380) MAIN: [KWS] frame=29950 vad=1 rms=0.09354 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (625760) AUDIO_OUT: [Speaker Playing] 50 frames (31 KB), RMS: 3099.1, Speed: 26.0 KB/s
I (626390) MAIN: [KWS] frame=30000 vad=1 rms=0.01998 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.31ms
I (626760) AUDIO_OUT: [Speaker Playing] 100 frames (62 KB), RMS: 2969.6, Speed: 28.4 KB/s
I (627380) MAIN: [KWS] frame=30050 vad=1 rms=0.01149 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (627760) AUDIO_OUT: [Speaker Playing] 150 frames (93 KB), RMS: 3087.3, Speed: 29.3 KB/s
I (628380) MAIN: [KWS] frame=30100 vad=1 rms=0.18222 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.20ms
I (628760) AUDIO_OUT: [Speaker Playing] 200 frames (125 KB), RMS: 3597.1, Speed: 29.8 KB/s
I (629380) MAIN: [KWS] frame=30150 vad=1 rms=0.04457 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (629760) AUDIO_OUT: [Speaker Playing] 250 frames (156 KB), RMS: 4063.3, Speed: 30.0 KB/s
I (630390) MAIN: [KWS] frame=30200 vad=1 rms=0.00747 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=13.54ms
I (630760) AUDIO_OUT: [Speaker Playing] 300 frames (187 KB), RMS: 2740.7, Speed: 30.2 KB/s
I (631390) MAIN: [KWS] frame=30250 vad=1 rms=0.00827 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.15ms
I (631760) AUDIO_OUT: [Speaker Playing] 350 frames (218 KB), RMS: 2763.8, Speed: 30.4 KB/s
I (632380) MAIN: [KWS] frame=30300 vad=1 rms=0.10505 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (632760) AUDIO_OUT: [Speaker Playing] 400 frames (250 KB), RMS: 3302.0, Speed: 30.5 KB/s
I (633390) MAIN: [KWS] frame=30350 vad=1 rms=0.07083 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.33ms
I (633760) AUDIO_OUT: [Speaker Playing] 450 frames (281 KB), RMS: 2661.3, Speed: 30.6 KB/s
I (634390) MAIN: [KWS] frame=30400 vad=1 rms=0.03838 score=0.0000 max_score=0.0156 hits=0 cd=0 nn=7.80ms
I (634760) AUDIO_OUT: [Speaker Playing] 500 frames (312 KB), RMS: 3765.8, Speed: 30.6 KB/s
I (635390) MAIN: [KWS] frame=30450 vad=1 rms=0.39707 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.11ms
I (635620) MAIN: [KWS-SPIKE] frame=30461 score=0.1328 hits=0 rms=0.04116
I (635680) MAIN: [KWS-SPIKE] frame=30465 score=0.2461 hits=0 rms=0.18870
I (635740) MAIN: [BARGE-IN] co the dang goi (score=0.453, mic_tb=0.2444 > 0.0313) -> ha loa con 25%
I (635740) MAIN: [KWS-SPIKE] frame=30468 score=0.4531 hits=0 rms=0.10131
I (635760) AUDIO_OUT: [Speaker Playing] 550 frames (343 KB), RMS: 3704.0, Speed: 30.7 KB/s
I (636380) MAIN: [KWS] frame=30500 vad=1 rms=0.03318 score=0.0000 max_score=0.4531 hits=0 cd=0 nn=6.16ms
I (636760) AUDIO_OUT: [Speaker Playing] 600 frames (375 KB), RMS: 1605.5, Speed: 30.7 KB/s
I (637380) MAIN: [KWS] frame=30550 vad=1 rms=0.00417 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (637740) AUDIO_OUT: [Speaker Playing] 650 frames (405 KB), RMS: 2712.1, Speed: 30.8 KB/s
I (638250) MAIN: [BARGE-IN] tra lai am luong loa
I (638380) MAIN: [KWS] frame=30600 vad=1 rms=0.00392 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (638740) AUDIO_OUT: [Speaker Playing] 700 frames (436 KB), RMS: 4468.2, Speed: 30.8 KB/s
I (639390) MAIN: [KWS] frame=30650 vad=1 rms=0.03742 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.93ms
I (639740) AUDIO_OUT: [Speaker Playing] 750 frames (468 KB), RMS: 3443.7, Speed: 30.8 KB/s
I (640380) MAIN: [KWS] frame=30700 vad=1 rms=0.01627 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (640740) AUDIO_OUT: [Speaker Playing] 800 frames (499 KB), RMS: 2680.2, Speed: 30.9 KB/s
I (641380) MAIN: [KWS] frame=30750 vad=0 rms=0.00249 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (641740) AUDIO_OUT: [Speaker Playing] 850 frames (530 KB), RMS: 3248.0, Speed: 30.9 KB/s
I (642380) MAIN: [KWS] frame=30800 vad=0 rms=0.00204 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.21ms
I (642740) AUDIO_OUT: [Speaker Playing] 900 frames (561 KB), RMS: 3186.5, Speed: 30.9 KB/s
I (643390) MAIN: [KWS] frame=30850 vad=1 rms=0.09220 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.08ms
I (643740) AUDIO_OUT: [Speaker Playing] 950 frames (593 KB), RMS: 3906.3, Speed: 30.9 KB/s
I (644390) MAIN: [KWS] frame=30900 vad=1 rms=0.25252 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.20ms
I (644740) AUDIO_OUT: [Speaker Playing] 1000 frames (624 KB), RMS: 1481.3, Speed: 30.9 KB/s
I (644970) MAIN: [KWS-SPIKE] frame=30929 score=0.2461 hits=0 rms=0.00338
I (644980) MAIN: [KWS-SPIKE] frame=30930 score=0.1133 hits=0 rms=0.00292
I (645000) MAIN: [KWS-SPIKE] frame=30931 score=0.1562 hits=0 rms=0.00549
I (645280) MAIN: [KWS-SPIKE] frame=30945 score=0.1836 hits=0 rms=0.00414
I (645310) MAIN: [BARGE-IN] co the dang goi (score=0.453, mic_tb=0.1668 > 0.0128) -> ha loa con 25%
I (645310) MAIN: [KWS-SPIKE] frame=30946 score=0.4531 hits=0 rms=0.00326
I (645320) MAIN: [KWS-SPIKE] frame=30947 score=0.3633 hits=0 rms=0.00270
I (645380) MAIN: [KWS] frame=30950 vad=0 rms=0.00252 score=0.0039 max_score=0.4531 hits=0 cd=0 nn=6.16ms
I (645740) AUDIO_OUT: [Speaker Playing] 1050 frames (655 KB), RMS: 2067.5, Speed: 31.0 KB/s
I (646390) MAIN: [KWS] frame=31000 vad=1 rms=0.00363 score=0.0000 max_score=0.0469 hits=0 cd=0 nn=11.19ms
I (646740) AUDIO_OUT: [Speaker Playing] 1100 frames (686 KB), RMS: 3947.9, Speed: 31.0 KB/s
I (647380) MAIN: [KWS] frame=31050 vad=1 rms=0.02558 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.16ms
I (647720) AUDIO_OUT: [Speaker Playing] 1150 frames (717 KB), RMS: 3857.1, Speed: 31.0 KB/s
I (647810) MAIN: [BARGE-IN] tra lai am luong loa
I (648380) MAIN: [KWS] frame=31100 vad=1 rms=0.08085 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.69ms
I (648720) AUDIO_OUT: [Speaker Playing] 1200 frames (748 KB), RMS: 2921.9, Speed: 31.0 KB/s
I (649380) MAIN: [KWS] frame=31150 vad=1 rms=0.00321 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.17ms
I (649720) AUDIO_OUT: [Speaker Playing] 1250 frames (780 KB), RMS: 2812.5, Speed: 31.0 KB/s
I (650380) MAIN: [KWS] frame=31200 vad=1 rms=0.05702 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (650720) AUDIO_OUT: [Speaker Playing] 1300 frames (811 KB), RMS: 3285.1, Speed: 31.0 KB/s
I (651390) MAIN: [KWS] frame=31250 vad=0 rms=0.00277 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.81ms
I (651720) AUDIO_OUT: [Speaker Playing] 1350 frames (842 KB), RMS: 2766.5, Speed: 31.0 KB/s
I (652380) MAIN: [KWS] frame=31300 vad=1 rms=0.03514 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.72ms
I (652720) AUDIO_OUT: [Speaker Playing] 1400 frames (873 KB), RMS: 3290.3, Speed: 31.0 KB/s
I (653380) MAIN: [KWS] frame=31350 vad=1 rms=0.00322 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (653720) AUDIO_OUT: [Speaker Playing] 1450 frames (905 KB), RMS: 2266.6, Speed: 31.0 KB/s
I (654380) MAIN: [KWS] frame=31400 vad=1 rms=0.08985 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.16ms
I (654720) AUDIO_OUT: [Speaker Playing] 1500 frames (936 KB), RMS: 2974.1, Speed: 31.0 KB/s
I (655380) MAIN: [KWS] frame=31450 vad=0 rms=0.00256 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.04ms
I (655720) AUDIO_OUT: [Speaker Playing] 1550 frames (967 KB), RMS: 4030.0, Speed: 31.0 KB/s
I (656380) MAIN: [KWS] frame=31500 vad=1 rms=0.04809 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.18ms
I (656720) AUDIO_OUT: [Speaker Playing] 1600 frames (998 KB), RMS: 1337.2, Speed: 31.1 KB/s
I (657390) MAIN: [KWS] frame=31550 vad=1 rms=0.01186 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (657720) AUDIO_OUT: [Speaker Playing] 1650 frames (1030 KB), RMS: 3995.9, Speed: 31.1 KB/s
I (658380) MAIN: [KWS] frame=31600 vad=0 rms=0.00257 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.56ms
I (658720) AUDIO_OUT: [Speaker Playing] 1700 frames (1061 KB), RMS: 2620.1, Speed: 31.1 KB/s
I (659380) MAIN: [KWS] frame=31650 vad=1 rms=0.31417 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.17ms
I (659720) AUDIO_OUT: [Speaker Playing] 1750 frames (1092 KB), RMS: 1951.4, Speed: 31.1 KB/s
I (660040) MAIN: [KWS-SPIKE] frame=31683 score=0.1133 hits=0 rms=0.19420
I (660090) MAIN: [BARGE-IN] co the dang goi (score=0.281, mic_tb=0.2026 > 0.0102) -> ha loa con 25%
I (660090) MAIN: [KWS-SPIKE] frame=31685 score=0.2812 hits=0 rms=0.03346
I (660100) MAIN: [BARGE-IN] CHAP NHAN: score=0.637 mic_tb=0.2028 can>=0.0101 (c=0.58)
I (660100) MAIN: [KWS-SPIKE] frame=31686 score=0.6367 hits=1 rms=0.01338
I (660110) MAIN: **************************************************
I (660110) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.6367) <<<
I (660120) MAIN:   Timing: DSP=1.10ms, NN=6.23ms, Total=8.03ms
I (660130) MAIN: **************************************************
I (660130) VOICE: --------------------------------------------------
I (660140) VOICE: [TRIGGER] User Interaction Event received
I (660140) VOICE: -> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới
I (660150) vika_be: -> cancel (reason=barge_in)
I (660160) AUDIO_OUT: Playback ABORTED (barge-in) - jitter buffer flushed
I (660220) vika_be: <- session_end (status=cancelled)
I (660220) vika_be: Luot ket thuc, status=cancelled
I (660220) vika_be: SRAM thap nhat trong luot: 24 KB
I (660240) AUDIO_OUT: I2S TX channel disabled -> MAX98357A in silent hardware shutdown
I (660240) AUDIO_OUT: ==================================================
I (660240) AUDIO_OUT:    [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!
I (660250) AUDIO_OUT: ==================================================
I (660260) AUDIO_OUT: Total Frames Played   : 1772 frames
I (660260) AUDIO_OUT: Total Bytes Played    : 1132800 bytes (1106.25 KB)
I (660270) AUDIO_OUT: Audio Duration        : 35.40 seconds
I (660270) AUDIO_OUT: Transfer Duration     : 35.69 seconds
I (660280) AUDIO_OUT: Throughput            : 31.0 KB/s
I (660280) AUDIO_OUT: Average Signal RMS    : 3045.5 (Active Voice Sound)
I (660290) AUDIO_OUT: Hardware Status       : MAX98357A I2S TX Working Flawlessly
I (660300) AUDIO_OUT: ==================================================
I (660250) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (660310) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (660320) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (660320) VOICE: -> Câu đáp: "Vâng em đây" (825 ms)
I (660320) vika_be: -> session_start (session_id=204c41f5-737c-45b6-87fa-5d3878651704, wake_score=0.637, pre_roll=4800)
I (660440) vika_be: <- session_ready
I (661310) DISPATCHER: Uplink live frames UNMUTED
I (661310) VOICE: -> Mic mở, đang nghe câu hỏi...
I (661320) MAIN: [KWS] het pha dang_phat: max_score=0.637 max_rms=0.5185
I (662000) VOICE: Streaming: 31 KB sent (1.0s audio), RMS: 1007.9
I (662430) MAIN: [KWS] frame=31700 vad=1 rms=0.13978 score=0.0000 max_score=0.6367 hits=0 cd=0 nn=9.09ms
I (663000) VOICE: Streaming: 62 KB sent (2.0s audio), RMS: 2078.1
I (663420) MAIN: [KWS] frame=31750 vad=1 rms=0.00438 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.85ms
I (664000) VOICE: Streaming: 93 KB sent (3.0s audio), RMS: 214.6
I (664230) vika_be: <- input_stop (reason=silence)
I (664230) vika_be: Server yeu cau dung thu (reason=silence) - ket thuc ghi am
I (664230) DISPATCHER: Uplink disabled.
I (664260) VOICE: All audio frames drained and sent successfully!
I (664260) vika_be: -> input_end (final_seq=149, total_samples=51520, reason=silence)
I (664260) VOICE: ==================================================
I (664260) VOICE: Uplink hoàn tất: 103040 bytes (3.22 giây audio)
I (664270) MAIN: [KWS] het pha dang_thu: max_score=0.066 max_rms=0.1751
I (664270) VOICE: ==================================================
I (664280) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (664290) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (664420) MAIN: [KWS] frame=31800 vad=0 rms=0.00277 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (664880) vika_ctl: SRAM: free 44 KB, min 26 KB, largest 25 KB
I (664900) vika_be: <- response_start (id=fbe5bd1e-09cc-476f-afdb-c29b44b90f23, kind=story, notice_samples=0)
I (664910) AUDIO_OUT: ==================================================
I (664910) AUDIO_OUT:    [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED
I (664920) AUDIO_OUT: ==================================================
I (664920) AUDIO_OUT: Hardware      : MAX98357A I2S TX Amplifier
I (664930) AUDIO_OUT: Format        : 16000 Hz, Mono (Duplicated Both Slots), S16LE
I (664940) AUDIO_OUT: Volume        : 20%
I (664940) AUDIO_OUT: Jitter Buffer : 20 KB (Pre-buffer threshold: 9600 bytes)
I (664950) AUDIO_OUT: Expected bytes: Stream mode
I (664950) AUDIO_OUT: Streaming audio to speaker in real-time...
I (664960) AUDIO_OUT: ==================================================
I (664950) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0036
I (665090) AUDIO_OUT: Pre-buffer ready (10240 bytes). Starting smooth I2S playback!
I (665420) MAIN: [KWS] frame=31850 vad=1 rms=0.09684 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.18ms
I (666090) AUDIO_OUT: [Speaker Playing] 50 frames (31 KB), RMS: 2311.4, Speed: 26.4 KB/s
I (666420) MAIN: [KWS] frame=31900 vad=1 rms=0.11383 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (667090) AUDIO_OUT: [Speaker Playing] 100 frames (62 KB), RMS: 1805.4, Speed: 28.6 KB/s
I (667420) MAIN: [KWS] frame=31950 vad=1 rms=0.08192 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (668090) AUDIO_OUT: [Speaker Playing] 150 frames (93 KB), RMS: 4220.1, Speed: 29.5 KB/s
I (668310) AUDIO_OUT: [VOLUME ADJUSTED] Current Volume: 30% (Delta: +10%)
I (668420) MAIN: [KWS] frame=32000 vad=1 rms=0.24275 score=0.0000 max_score=0.0078 hits=0 cd=0 nn=6.16ms
I (669090) AUDIO_OUT: [Speaker Playing] 200 frames (125 KB), RMS: 3506.0, Speed: 29.9 KB/s
I (669420) MAIN: [KWS] frame=32050 vad=1 rms=0.18748 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (670090) AUDIO_OUT: [Speaker Playing] 250 frames (156 KB), RMS: 1069.8, Speed: 30.1 KB/s
I (670420) MAIN: [KWS] frame=32100 vad=1 rms=0.01338 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (671090) AUDIO_OUT: [Speaker Playing] 300 frames (187 KB), RMS: 4176.8, Speed: 30.3 KB/s
I (671430) MAIN: [KWS] frame=32150 vad=1 rms=0.01995 score=0.0000 max_score=0.0117 hits=0 cd=0 nn=7.39ms
I (672090) AUDIO_OUT: [Speaker Playing] 350 frames (218 KB), RMS: 1401.8, Speed: 30.5 KB/s
I (672430) MAIN: [KWS] frame=32200 vad=1 rms=0.02192 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.89ms
I (673090) AUDIO_OUT: [Speaker Playing] 400 frames (250 KB), RMS: 3715.0, Speed: 30.6 KB/s
I (673430) MAIN: [KWS] frame=32250 vad=1 rms=0.01549 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.63ms
I (674090) AUDIO_OUT: [Speaker Playing] 450 frames (281 KB), RMS: 2645.1, Speed: 30.6 KB/s
I (674420) MAIN: [KWS] frame=32300 vad=1 rms=0.19220 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.33ms
I (675090) AUDIO_OUT: [Speaker Playing] 500 frames (312 KB), RMS: 2035.9, Speed: 30.7 KB/s
I (675430) MAIN: [KWS] frame=32350 vad=1 rms=0.29324 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.61ms
I (676090) AUDIO_OUT: [Speaker Playing] 550 frames (343 KB), RMS: 3357.3, Speed: 30.7 KB/s
I (676420) MAIN: [KWS] frame=32400 vad=1 rms=0.03054 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.31ms
I (677090) AUDIO_OUT: [Speaker Playing] 600 frames (375 KB), RMS: 3082.9, Speed: 30.8 KB/s
I (677430) MAIN: [KWS] frame=32450 vad=1 rms=0.01014 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.55ms
I (678090) AUDIO_OUT: [Speaker Playing] 650 frames (406 KB), RMS: 2964.1, Speed: 30.8 KB/s
I (678420) MAIN: [KWS] frame=32500 vad=1 rms=0.00308 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (679090) AUDIO_OUT: [Speaker Playing] 700 frames (437 KB), RMS: 868.5, Speed: 30.8 KB/s
I (679420) MAIN: [KWS] frame=32550 vad=1 rms=0.14829 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (680090) AUDIO_OUT: [Speaker Playing] 750 frames (468 KB), RMS: 3058.6, Speed: 30.9 KB/s
I (680420) MAIN: [KWS] frame=32600 vad=1 rms=0.02409 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (681090) AUDIO_OUT: [Speaker Playing] 800 frames (500 KB), RMS: 3431.8, Speed: 30.9 KB/s
I (681420) MAIN: [KWS] frame=32650 vad=1 rms=0.01576 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (682090) AUDIO_OUT: [Speaker Playing] 850 frames (531 KB), RMS: 2409.9, Speed: 30.9 KB/s
I (682430) MAIN: [KWS] frame=32700 vad=1 rms=0.00548 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.93ms
I (683090) AUDIO_OUT: [Speaker Playing] 900 frames (562 KB), RMS: 3924.4, Speed: 30.9 KB/s
I (683420) MAIN: [KWS] frame=32750 vad=0 rms=0.00274 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (684090) AUDIO_OUT: [Speaker Playing] 950 frames (593 KB), RMS: 3062.5, Speed: 31.0 KB/s
I (684420) MAIN: [KWS] frame=32800 vad=1 rms=0.00955 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.15ms
I (685090) AUDIO_OUT: [Speaker Playing] 1000 frames (625 KB), RMS: 3072.1, Speed: 31.0 KB/s
I (685420) MAIN: [KWS] frame=32850 vad=1 rms=0.00361 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (686090) AUDIO_OUT: [Speaker Playing] 1050 frames (656 KB), RMS: 3957.6, Speed: 31.0 KB/s
I (686420) MAIN: [KWS] frame=32900 vad=1 rms=0.08499 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.21ms
I (687090) AUDIO_OUT: [Speaker Playing] 1100 frames (687 KB), RMS: 3705.7, Speed: 31.0 KB/s
I (687430) MAIN: [KWS] frame=32950 vad=0 rms=0.00221 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.18ms
I (688090) AUDIO_OUT: [Speaker Playing] 1150 frames (718 KB), RMS: 3379.1, Speed: 31.0 KB/s
I (688420) MAIN: [KWS] frame=33000 vad=1 rms=0.16450 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.50ms
I (689090) AUDIO_OUT: [Speaker Playing] 1200 frames (750 KB), RMS: 1791.8, Speed: 31.0 KB/s
I (689420) MAIN: [KWS] frame=33050 vad=1 rms=0.00418 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.33ms
I (690090) AUDIO_OUT: [Speaker Playing] 1250 frames (781 KB), RMS: 1803.2, Speed: 31.0 KB/s
I (690420) MAIN: [KWS] frame=33100 vad=1 rms=0.10560 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.64ms
I (691090) AUDIO_OUT: [Speaker Playing] 1300 frames (812 KB), RMS: 4077.6, Speed: 31.0 KB/s
I (691420) MAIN: [KWS] frame=33150 vad=1 rms=0.23384 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (692090) AUDIO_OUT: [Speaker Playing] 1350 frames (843 KB), RMS: 2636.4, Speed: 31.0 KB/s
I (692280) MAIN: [BARGE-IN] co the dang goi (score=0.281, mic_tb=0.1706 > 0.0241) -> ha loa con 25%
I (692280) MAIN: [KWS-SPIKE] frame=33193 score=0.2812 hits=0 rms=0.00830
I (692300) MAIN: [KWS-SPIKE] frame=33194 score=0.5469 hits=1 rms=0.00644
I (692330) MAIN: [KWS-SPIKE] frame=33195 score=0.2461 hits=0 rms=0.02134
I (692420) MAIN: [KWS] frame=33200 vad=1 rms=0.11500 score=0.0000 max_score=0.5469 hits=0 cd=0 nn=6.36ms
I (693090) AUDIO_OUT: [Speaker Playing] 1400 frames (875 KB), RMS: 2945.3, Speed: 31.0 KB/s
I (693430) MAIN: [KWS] frame=33250 vad=1 rms=0.02680 score=0.0000 max_score=0.0938 hits=0 cd=0 nn=8.61ms
I (694090) AUDIO_OUT: [Speaker Playing] 1450 frames (906 KB), RMS: 3625.0, Speed: 31.1 KB/s
I (694420) MAIN: [KWS] frame=33300 vad=1 rms=0.36841 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (694700) MAIN: [KWS-SPIKE] frame=33314 score=0.1133 hits=0 rms=0.02468
I (694720) MAIN: [KWS-SPIKE] frame=33315 score=0.3633 hits=0 rms=0.02079
I (694780) MAIN: [BARGE-IN] tra lai am luong loa
I (694790) MAIN: [KWS-SPIKE] frame=33318 score=0.2812 hits=0 rms=0.01415
I (694800) MAIN: [KWS-SPIKE] frame=33319 score=0.4062 hits=0 rms=0.01833
I (695080) MAIN: [KWS-SPIKE] frame=33333 score=0.2109 hits=0 rms=0.01923
I (695090) AUDIO_OUT: [Speaker Playing] 1500 frames (937 KB), RMS: 1057.7, Speed: 31.1 KB/s
I (695110) MAIN: [KWS-SPIKE] frame=33334 score=0.2812 hits=0 rms=0.02574
I (695120) MAIN: [KWS-SPIKE] frame=33335 score=0.1562 hits=0 rms=0.02796
I (695420) MAIN: [KWS] frame=33350 vad=1 rms=0.00693 score=0.0000 max_score=0.4062 hits=0 cd=0 nn=6.20ms
I (696090) AUDIO_OUT: [Speaker Playing] 1550 frames (968 KB), RMS: 1937.1, Speed: 31.1 KB/s
I (696430) MAIN: [KWS] frame=33400 vad=1 rms=0.00547 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=12.06ms
I (697090) AUDIO_OUT: [Speaker Playing] 1600 frames (1000 KB), RMS: 3411.4, Speed: 31.1 KB/s
I (697420) MAIN: [KWS] frame=33450 vad=1 rms=0.19083 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (698090) AUDIO_OUT: [Speaker Playing] 1650 frames (1031 KB), RMS: 3419.3, Speed: 31.1 KB/s
I (698430) MAIN: [KWS] frame=33500 vad=1 rms=0.05535 score=0.0547 max_score=0.0547 hits=0 cd=0 nn=8.90ms
I (699090) AUDIO_OUT: [Speaker Playing] 1700 frames (1062 KB), RMS: 2517.4, Speed: 31.1 KB/s
I (699420) MAIN: [KWS] frame=33550 vad=0 rms=0.00229 score=0.0000 max_score=0.0547 hits=0 cd=0 nn=6.16ms
I (700090) AUDIO_OUT: [Speaker Playing] 1750 frames (1093 KB), RMS: 3211.5, Speed: 31.1 KB/s
I (700430) MAIN: [KWS] frame=33600 vad=1 rms=0.01835 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=16.92ms
I (701090) AUDIO_OUT: [Speaker Playing] 1800 frames (1125 KB), RMS: 4025.9, Speed: 31.1 KB/s
I (701420) MAIN: [KWS] frame=33650 vad=1 rms=0.00435 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (702090) AUDIO_OUT: [Speaker Playing] 1850 frames (1156 KB), RMS: 2711.8, Speed: 31.1 KB/s
I (702420) MAIN: [KWS] frame=33700 vad=0 rms=0.00269 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (703090) AUDIO_OUT: [Speaker Playing] 1900 frames (1187 KB), RMS: 2727.0, Speed: 31.1 KB/s
I (703430) MAIN: [KWS] frame=33750 vad=1 rms=0.09617 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.16ms
I (704090) AUDIO_OUT: [Speaker Playing] 1950 frames (1218 KB), RMS: 4037.5, Speed: 31.1 KB/s
I (704430) MAIN: [KWS] frame=33800 vad=1 rms=0.03641 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=13.17ms
I (705090) AUDIO_OUT: [Speaker Playing] 2000 frames (1250 KB), RMS: 1836.9, Speed: 31.1 KB/s
I (705420) MAIN: [KWS] frame=33850 vad=1 rms=0.09018 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.94ms
I (706090) AUDIO_OUT: [Speaker Playing] 2050 frames (1281 KB), RMS: 3389.8, Speed: 31.1 KB/s
I (706420) MAIN: [KWS] frame=33900 vad=1 rms=0.00682 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.36ms
I (707090) AUDIO_OUT: [Speaker Playing] 2100 frames (1312 KB), RMS: 3126.7, Speed: 31.1 KB/s
I (707420) MAIN: [KWS] frame=33950 vad=1 rms=0.04877 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (708090) AUDIO_OUT: [Speaker Playing] 2150 frames (1343 KB), RMS: 2841.6, Speed: 31.1 KB/s
I (708420) MAIN: [KWS] frame=34000 vad=1 rms=0.00655 score=0.0000 max_score=0.0117 hits=0 cd=0 nn=6.14ms
I (709090) AUDIO_OUT: [Speaker Playing] 2200 frames (1374 KB), RMS: 3328.8, Speed: 31.1 KB/s
I (709420) MAIN: [KWS] frame=34050 vad=1 rms=0.26080 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.41ms
I (710070) AUDIO_OUT: [Speaker Playing] 2250 frames (1405 KB), RMS: 2413.9, Speed: 31.1 KB/s
I (710420) MAIN: [KWS] frame=34100 vad=1 rms=0.02458 score=0.0000 max_score=0.0664 hits=0 cd=0 nn=6.30ms
I (711080) AUDIO_OUT: [Speaker Playing] 2300 frames (1436 KB), RMS: 3416.1, Speed: 31.1 KB/s
I (711430) MAIN: [KWS] frame=34150 vad=1 rms=0.02886 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.44ms
I (712070) AUDIO_OUT: [Speaker Playing] 2350 frames (1468 KB), RMS: 2691.1, Speed: 31.1 KB/s
I (712420) MAIN: [KWS] frame=34200 vad=1 rms=0.02653 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (713070) AUDIO_OUT: [Speaker Playing] 2400 frames (1499 KB), RMS: 3839.0, Speed: 31.1 KB/s
I (713430) MAIN: [KWS] frame=34250 vad=1 rms=0.04519 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.09ms
I (714050) AUDIO_OUT: [Speaker Playing] 2450 frames (1530 KB), RMS: 4695.9, Speed: 31.1 KB/s
I (714420) MAIN: [KWS] frame=34300 vad=1 rms=0.12442 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (715050) AUDIO_OUT: [Speaker Playing] 2500 frames (1561 KB), RMS: 1302.7, Speed: 31.1 KB/s
I (715430) MAIN: [KWS] frame=34350 vad=1 rms=0.00385 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.21ms
I (716050) AUDIO_OUT: [Speaker Playing] 2550 frames (1592 KB), RMS: 2025.6, Speed: 31.1 KB/s
I (716420) MAIN: [KWS] frame=34400 vad=1 rms=0.01649 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (717050) AUDIO_OUT: [Speaker Playing] 2600 frames (1623 KB), RMS: 3030.8, Speed: 31.1 KB/s
I (717430) MAIN: [KWS] frame=34450 vad=1 rms=0.00582 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=7.65ms
I (718050) AUDIO_OUT: [Speaker Playing] 2650 frames (1655 KB), RMS: 4117.3, Speed: 31.1 KB/s
I (718420) MAIN: [KWS] frame=34500 vad=1 rms=0.17750 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.10ms
I (719050) AUDIO_OUT: [Speaker Playing] 2700 frames (1686 KB), RMS: 1838.3, Speed: 31.1 KB/s
I (719420) MAIN: [KWS] frame=34550 vad=1 rms=0.18461 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (720050) AUDIO_OUT: [Speaker Playing] 2750 frames (1717 KB), RMS: 3471.3, Speed: 31.1 KB/s
I (720420) MAIN: [KWS] frame=34600 vad=1 rms=0.00397 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (721050) AUDIO_OUT: [Speaker Playing] 2800 frames (1748 KB), RMS: 3266.5, Speed: 31.1 KB/s
I (721420) MAIN: [KWS] frame=34650 vad=1 rms=0.17637 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (722050) AUDIO_OUT: [Speaker Playing] 2850 frames (1780 KB), RMS: 2431.9, Speed: 31.1 KB/s
I (722180) MAIN: [BARGE-IN] co the dang goi (score=0.453, mic_tb=0.2097 > 0.0205) -> ha loa con 25%
I (722180) MAIN: [KWS-SPIKE] frame=34688 score=0.4531 hits=0 rms=0.01735
I (722210) MAIN: [BARGE-IN] CHAP NHAN: score=0.969 mic_tb=0.2091 can>=0.0199 (c=0.56)
I (722210) MAIN: [KWS-SPIKE] frame=34689 score=0.9688 hits=1 rms=0.00780
I (722210) MAIN: **************************************************
I (722220) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.9688) <<<
I (722230) MAIN:   Timing: DSP=2.00ms, NN=8.05ms, Total=10.79ms
I (722230) MAIN: **************************************************
I (722240) VOICE: --------------------------------------------------
I (722240) VOICE: [TRIGGER] User Interaction Event received
I (722250) VOICE: -> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới
I (722260) vika_be: -> cancel (reason=barge_in)
I (722260) AUDIO_OUT: Playback ABORTED (barge-in) - jitter buffer flushed
I (722350) vika_be: <- session_end (status=cancelled)
I (722350) AUDIO_OUT: I2S TX channel disabled -> MAX98357A in silent hardware shutdown
I (722350) AUDIO_OUT: ==================================================
I (722350) AUDIO_OUT:    [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!
I (722360) AUDIO_OUT: ==================================================
I (722370) AUDIO_OUT: Total Frames Played   : 2860 frames
I (722370) AUDIO_OUT: Total Bytes Played    : 1829120 bytes (1786.25 KB)
I (722380) AUDIO_OUT: Audio Duration        : 57.16 seconds
I (722380) AUDIO_OUT: Transfer Duration     : 57.44 seconds
I (722390) AUDIO_OUT: Throughput            : 31.1 KB/s
I (722390) AUDIO_OUT: Average Signal RMS    : 2904.9 (Active Voice Sound)
I (722400) AUDIO_OUT: Hardware Status       : MAX98357A I2S TX Working Flawlessly
I (722410) AUDIO_OUT: ==================================================
I (722350) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (722420) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (722350) vika_be: Luot ket thuc, status=cancelled
I (722430) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (722430) vika_be: SRAM thap nhat trong luot: 26 KB
I (722430) VOICE: -> Câu đáp: "Dạ" (357 ms)
I (722440) VOICE: Chờ server kết thúc phiên cũ trước khi mở phiên mới...
I (722460) vika_be: -> session_start (session_id=150602cc-f566-47d0-b696-574436b5de8a, wake_score=0.969, pre_roll=4800)
I (722560) vika_be: <- session_ready
I (722950) DISPATCHER: Uplink live frames UNMUTED
I (722950) VOICE: -> Mic mở, đang nghe câu hỏi...
I (722960) MAIN: [KWS] het pha dang_phat: max_score=0.969 max_rms=0.5221
I (722960) MAIN: [KWS-SPIKE] frame=34690 score=0.8164 hits=0 rms=0.02154
I (722970) MAIN: **************************************************
I (722970) MAIN:   >>> WAKE WORD DETECTED: 'ViKa' (Score: 0.8164) <<<
I (722980) MAIN:   Timing: DSP=1.13ms, NN=10.54ms, Total=12.42ms
I (722980) MAIN: **************************************************
I (722990) VOICE: --------------------------------------------------
I (723000) VOICE: [TRIGGER] User Interaction Event received
I (723000) VOICE: -> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới
I (723010) DISPATCHER: Uplink disabled.
I (723010) vika_be: -> cancel (reason=barge_in)
I (723020) VOICE: All audio frames drained and sent successfully!
I (723020) VOICE: ==================================================
I (723030) VOICE: Uplink hoàn tất: 11520 bytes (0.36 giây audio)
I (723030) VOICE: ==================================================
I (723040) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (723050) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (723060) DISPATCHER: Uplink live frames MUTED (dang phat cau dap)
I (723060) DISPATCHER: Uplink enabled: Flushed 15 Pre-roll frames (0.30s) to server RingBuffer
I (723070) vika_be: <- session_end (status=cancelled)
I (723070) VOICE: -> Câu đáp: "Vâng em đây" (825 ms)
I (723070) VOICE: Mic WebSocket Send Task started (Drain Mode, Max Chunk 2560B)
I (723080) vika_be: Luot ket thuc, status=cancelled
I (723080) VOICE: Chờ server kết thúc phiên cũ trước khi mở phiên mới...
I (723090) vika_be: SRAM thap nhat trong luot: 26 KB
I (723100) vika_be: -> session_start (session_id=6da0eb99-5b22-48ef-82af-dbdc1c6d7543, wake_score=0.816, pre_roll=4800)
I (723210) vika_be: <- session_ready
I (724060) DISPATCHER: Uplink live frames UNMUTED
I (724060) VOICE: -> Mic mở, đang nghe câu hỏi...
I (724760) VOICE: Streaming: 31 KB sent (1.0s audio), RMS: 1713.1
I (725210) MAIN: [KWS] frame=34700 vad=1 rms=0.06692 score=0.0000 max_score=0.9688 hits=0 cd=0 nn=9.56ms
I (725240) vika_ctl: SRAM: free 32 KB, min 26 KB, largest 20 KB
I (725760) VOICE: Streaming: 62 KB sent (2.0s audio), RMS: 2669.8
I (726210) MAIN: [KWS] frame=34750 vad=1 rms=0.00414 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.19ms
I (726490) vika_be: <- input_stop (reason=silence)
I (726490) vika_be: Server yeu cau dung thu (reason=silence) - ket thuc ghi am
I (726490) DISPATCHER: Uplink disabled.
I (726520) VOICE: All audio frames drained and sent successfully!
I (726520) vika_be: -> input_end (final_seq=118, total_samples=43520, reason=silence)
I (726520) VOICE: ==================================================
I (726520) VOICE: Uplink hoàn tất: 87040 bytes (2.72 giây audio)
I (726530) MAIN: [KWS] het pha dang_thu: max_score=0.816 max_rms=0.1343
I (726530) VOICE: ==================================================
I (726540) DISPATCHER: KWS Queue registered to Audio Dispatcher
I (726550) VOICE: [KWS] Queue re-registered, back to idle listening mode.
I (727080) vika_be: <- response_start (id=31f37b53-c870-426a-9439-a4bc7c950459, kind=story, notice_samples=0)
I (727090) AUDIO_OUT: ==================================================
I (727090) AUDIO_OUT:    [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED
I (727090) AUDIO_OUT: ==================================================
I (727110) AUDIO_OUT: Hardware      : MAX98357A I2S TX Amplifier
I (727110) AUDIO_OUT: Format        : 16000 Hz, Mono (Duplicated Both Slots), S16LE
I (727110) AUDIO_OUT: Volume        : 30%
I (727120) AUDIO_OUT: Jitter Buffer : 20 KB (Pre-buffer threshold: 9600 bytes)
I (727130) AUDIO_OUT: Expected bytes: Stream mode
I (727130) AUDIO_OUT: Streaming audio to speaker in real-time...
I (727140) AUDIO_OUT: ==================================================
I (727110) MAIN: [KWS] het pha cho_server: max_score=0.000 max_rms=0.0045
I (727200) MAIN: [KWS] frame=34800 vad=0 rms=0.00214 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (727310) AUDIO_OUT: Pre-buffer ready (10240 bytes). Starting smooth I2S playback!
I (728200) MAIN: [KWS] frame=34850 vad=1 rms=0.00382 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.12ms
I (728310) AUDIO_OUT: [Speaker Playing] 50 frames (31 KB), RMS: 4018.7, Speed: 25.6 KB/s
I (729200) MAIN: [KWS] frame=34900 vad=1 rms=0.00709 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.23ms
I (729310) AUDIO_OUT: [Speaker Playing] 100 frames (62 KB), RMS: 1294.9, Speed: 28.1 KB/s
I (730200) MAIN: [KWS] frame=34950 vad=1 rms=0.09192 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.73ms
I (730310) AUDIO_OUT: [Speaker Playing] 150 frames (93 KB), RMS: 3729.8, Speed: 29.1 KB/s
I (731200) MAIN: [KWS] frame=35000 vad=1 rms=0.03015 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (731310) AUDIO_OUT: [Speaker Playing] 200 frames (125 KB), RMS: 3026.5, Speed: 29.6 KB/s
I (732200) MAIN: [KWS] frame=35050 vad=1 rms=0.03589 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (732310) AUDIO_OUT: [Speaker Playing] 250 frames (156 KB), RMS: 2764.7, Speed: 29.9 KB/s
I (733210) MAIN: [KWS] frame=35100 vad=1 rms=0.00444 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.13ms
I (733310) AUDIO_OUT: [Speaker Playing] 300 frames (187 KB), RMS: 3112.3, Speed: 30.1 KB/s
I (734200) MAIN: [KWS] frame=35150 vad=1 rms=0.12798 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.37ms
I (734310) AUDIO_OUT: [Speaker Playing] 350 frames (218 KB), RMS: 1559.8, Speed: 30.3 KB/s
I (735200) MAIN: [KWS] frame=35200 vad=0 rms=0.00258 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.54ms
I (735310) AUDIO_OUT: [Speaker Playing] 400 frames (250 KB), RMS: 1689.1, Speed: 30.4 KB/s
I (736210) MAIN: [KWS] frame=35250 vad=1 rms=0.00409 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.16ms
I (736310) AUDIO_OUT: [Speaker Playing] 450 frames (281 KB), RMS: 3568.2, Speed: 30.5 KB/s
I (737200) MAIN: [KWS] frame=35300 vad=0 rms=0.00270 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (737310) AUDIO_OUT: [Speaker Playing] 500 frames (312 KB), RMS: 2073.2, Speed: 30.6 KB/s
I (738210) MAIN: [KWS] frame=35350 vad=1 rms=0.00407 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.88ms
I (738310) AUDIO_OUT: [Speaker Playing] 550 frames (343 KB), RMS: 2611.2, Speed: 30.6 KB/s
I (739200) MAIN: [KWS] frame=35400 vad=1 rms=0.07807 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (739310) AUDIO_OUT: [Speaker Playing] 600 frames (375 KB), RMS: 4002.1, Speed: 30.7 KB/s
I (740200) MAIN: [KWS] frame=35450 vad=1 rms=0.01189 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.31ms
I (740310) AUDIO_OUT: [Speaker Playing] 650 frames (406 KB), RMS: 4083.3, Speed: 30.7 KB/s
I (741200) MAIN: [KWS] frame=35500 vad=1 rms=0.00342 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (741350) AUDIO_OUT: [Speaker Playing] 700 frames (437 KB), RMS: 1690.3, Speed: 30.7 KB/s
I (742200) MAIN: [KWS] frame=35550 vad=1 rms=0.01130 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (742310) AUDIO_OUT: [Speaker Playing] 750 frames (468 KB), RMS: 3229.1, Speed: 30.8 KB/s
I (743200) MAIN: [KWS] frame=35600 vad=0 rms=0.00284 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (743310) AUDIO_OUT: [Speaker Playing] 800 frames (500 KB), RMS: 2632.7, Speed: 30.8 KB/s
I (744200) MAIN: [KWS] frame=35650 vad=1 rms=0.06820 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (744310) AUDIO_OUT: [Speaker Playing] 850 frames (531 KB), RMS: 4146.7, Speed: 30.8 KB/s
I (745200) MAIN: [KWS] frame=35700 vad=0 rms=0.00257 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (745310) AUDIO_OUT: [Speaker Playing] 900 frames (562 KB), RMS: 1622.1, Speed: 30.9 KB/s
I (746210) MAIN: [KWS] frame=35750 vad=1 rms=0.31130 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.24ms
I (746310) AUDIO_OUT: [Speaker Playing] 950 frames (593 KB), RMS: 2001.4, Speed: 30.9 KB/s
I (747200) MAIN: [KWS] frame=35800 vad=1 rms=0.07666 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.86ms
I (747310) AUDIO_OUT: [Speaker Playing] 1000 frames (625 KB), RMS: 2624.0, Speed: 30.9 KB/s
I (748200) MAIN: [KWS] frame=35850 vad=1 rms=0.02758 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (748310) AUDIO_OUT: [Speaker Playing] 1050 frames (656 KB), RMS: 2872.8, Speed: 30.9 KB/s
I (749200) MAIN: [KWS] frame=35900 vad=1 rms=0.13291 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (749310) AUDIO_OUT: [Speaker Playing] 1100 frames (687 KB), RMS: 3256.7, Speed: 30.9 KB/s
I (750200) MAIN: [KWS] frame=35950 vad=1 rms=0.00317 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.71ms
I (750310) AUDIO_OUT: [Speaker Playing] 1150 frames (718 KB), RMS: 2236.6, Speed: 31.0 KB/s
I (751200) MAIN: [KWS] frame=36000 vad=1 rms=0.18316 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.31ms
I (751310) AUDIO_OUT: [Speaker Playing] 1200 frames (750 KB), RMS: 1992.4, Speed: 31.0 KB/s
I (752210) MAIN: [KWS] frame=36050 vad=1 rms=0.05582 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.11ms
I (752310) AUDIO_OUT: [Speaker Playing] 1250 frames (781 KB), RMS: 3643.0, Speed: 31.0 KB/s
I (753200) MAIN: [KWS] frame=36100 vad=1 rms=0.00342 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (753310) AUDIO_OUT: [Speaker Playing] 1300 frames (812 KB), RMS: 2951.1, Speed: 31.0 KB/s
I (754200) MAIN: [KWS] frame=36150 vad=1 rms=0.00473 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.04ms
I (754290) AUDIO_OUT: [Speaker Playing] 1350 frames (842 KB), RMS: 1676.7, Speed: 31.0 KB/s
I (755200) MAIN: [KWS] frame=36200 vad=1 rms=0.00927 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (755290) AUDIO_OUT: [Speaker Playing] 1400 frames (873 KB), RMS: 4067.1, Speed: 31.0 KB/s
I (756200) MAIN: [KWS] frame=36250 vad=1 rms=0.04487 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (756290) AUDIO_OUT: [Speaker Playing] 1450 frames (905 KB), RMS: 2754.0, Speed: 31.0 KB/s
I (757210) MAIN: [KWS] frame=36300 vad=1 rms=0.00388 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.55ms
I (757290) AUDIO_OUT: [Speaker Playing] 1500 frames (936 KB), RMS: 2431.9, Speed: 31.0 KB/s
I (758200) MAIN: [KWS] frame=36350 vad=1 rms=0.00349 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (758290) AUDIO_OUT: [Speaker Playing] 1550 frames (967 KB), RMS: 3377.5, Speed: 31.0 KB/s
I (759210) MAIN: [KWS] frame=36400 vad=1 rms=0.00456 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=13.70ms
I (759300) AUDIO_OUT: [Speaker Playing] 1600 frames (998 KB), RMS: 1340.7, Speed: 31.0 KB/s
I (760210) MAIN: [KWS] frame=36450 vad=1 rms=0.00912 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.52ms
I (760290) AUDIO_OUT: [Speaker Playing] 1650 frames (1030 KB), RMS: 4766.5, Speed: 31.0 KB/s
I (761200) MAIN: [KWS] frame=36500 vad=1 rms=0.02852 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (761290) AUDIO_OUT: [Speaker Playing] 1700 frames (1061 KB), RMS: 2030.7, Speed: 31.0 KB/s
I (762200) MAIN: [KWS] frame=36550 vad=1 rms=0.22165 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (762290) AUDIO_OUT: [Speaker Playing] 1750 frames (1092 KB), RMS: 3082.8, Speed: 31.0 KB/s
I (763200) MAIN: [KWS] frame=36600 vad=1 rms=0.00782 score=0.0000 max_score=0.0391 hits=0 cd=0 nn=6.71ms
I (763290) AUDIO_OUT: [Speaker Playing] 1800 frames (1123 KB), RMS: 3.9, Speed: 31.0 KB/s
I (764200) MAIN: [KWS] frame=36650 vad=1 rms=0.00690 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (764290) AUDIO_OUT: [Speaker Playing] 1850 frames (1155 KB), RMS: 3236.1, Speed: 31.0 KB/s
I (765200) MAIN: [KWS] frame=36700 vad=1 rms=0.00539 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (765290) AUDIO_OUT: [Speaker Playing] 1900 frames (1186 KB), RMS: 2450.9, Speed: 31.1 KB/s
I (766200) MAIN: [KWS] frame=36750 vad=1 rms=0.14432 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.80ms
I (766290) AUDIO_OUT: [Speaker Playing] 1950 frames (1217 KB), RMS: 3461.0, Speed: 31.1 KB/s
I (767200) MAIN: [KWS] frame=36800 vad=1 rms=0.01132 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (767290) AUDIO_OUT: [Speaker Playing] 2000 frames (1248 KB), RMS: 3039.7, Speed: 31.1 KB/s
I (768210) MAIN: [KWS] frame=36850 vad=0 rms=0.00283 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.05ms
I (768290) AUDIO_OUT: [Speaker Playing] 2050 frames (1280 KB), RMS: 3030.7, Speed: 31.1 KB/s
I (769200) MAIN: [KWS-SPIKE] frame=36900 score=0.2461 hits=0 rms=0.00333
I (769200) MAIN: [KWS] frame=36900 vad=1 rms=0.00333 score=0.2461 max_score=0.2461 hits=0 cd=0 nn=6.16ms
I (769290) AUDIO_OUT: [Speaker Playing] 2100 frames (1311 KB), RMS: 1956.8, Speed: 31.1 KB/s
I (769710) MAIN: [KWS-SPIKE] frame=36925 score=0.1562 hits=0 rms=0.01609
I (769720) MAIN: [KWS-SPIKE] frame=36926 score=0.2109 hits=0 rms=0.00800
I (769740) MAIN: [BARGE-IN] co the dang goi (score=0.281, mic_tb=0.0945 > 0.0194) -> ha loa con 25%
I (769750) MAIN: [KWS-SPIKE] frame=36927 score=0.2812 hits=0 rms=0.00777
I (770200) MAIN: [KWS] frame=36950 vad=1 rms=0.04332 score=0.0000 max_score=0.2812 hits=0 cd=0 nn=6.27ms
I (770290) AUDIO_OUT: [Speaker Playing] 2150 frames (1342 KB), RMS: 4587.2, Speed: 31.1 KB/s
I (771200) MAIN: [KWS] frame=37000 vad=1 rms=0.05928 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (771290) AUDIO_OUT: [Speaker Playing] 2200 frames (1373 KB), RMS: 2311.0, Speed: 31.1 KB/s
I (772210) MAIN: [KWS] frame=37050 vad=1 rms=0.00950 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.10ms
I (772270) MAIN: [BARGE-IN] tra lai am luong loa
I (772290) AUDIO_OUT: [Speaker Playing] 2250 frames (1405 KB), RMS: 4404.7, Speed: 31.1 KB/s
I (773200) MAIN: [KWS] frame=37100 vad=1 rms=0.22003 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.11ms
I (773250) AUDIO_OUT: [Speaker Playing] 2300 frames (1435 KB), RMS: 2622.3, Speed: 31.1 KB/s
I (774210) MAIN: [KWS] frame=37150 vad=1 rms=0.03051 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (774250) AUDIO_OUT: [Speaker Playing] 2350 frames (1466 KB), RMS: 2819.2, Speed: 31.1 KB/s
I (775200) MAIN: [KWS] frame=37200 vad=0 rms=0.00259 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.87ms
I (775250) AUDIO_OUT: [Speaker Playing] 2400 frames (1497 KB), RMS: 2139.7, Speed: 31.1 KB/s
I (775750) AUDIO_OUT: [VOLUME ADJUSTED] Current Volume: 20% (Delta: -10%)
I (776200) MAIN: [KWS] frame=37250 vad=1 rms=0.02456 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.20ms
I (776280) AUDIO_OUT: [Speaker Playing] 2450 frames (1528 KB), RMS: 1683.8, Speed: 31.1 KB/s
I (776290) AUDIO_OUT: [VOLUME ADJUSTED] Current Volume: 10% (Delta: -10%)
I (777200) MAIN: [KWS] frame=37300 vad=1 rms=0.01166 score=0.0000 max_score=0.0664 hits=0 cd=0 nn=6.63ms
I (777270) AUDIO_OUT: [Speaker Playing] 2500 frames (1560 KB), RMS: 3012.4, Speed: 31.1 KB/s
I (778200) MAIN: [KWS] frame=37350 vad=1 rms=0.00382 score=0.0000 max_score=0.0469 hits=0 cd=0 nn=6.15ms
I (778270) AUDIO_OUT: [Speaker Playing] 2550 frames (1591 KB), RMS: 2634.1, Speed: 31.1 KB/s
I (779200) MAIN: [KWS] frame=37400 vad=0 rms=0.00213 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (779270) AUDIO_OUT: [Speaker Playing] 2600 frames (1622 KB), RMS: 2810.0, Speed: 31.1 KB/s
I (780200) MAIN: [KWS] frame=37450 vad=1 rms=0.01552 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.79ms
I (780270) AUDIO_OUT: [Speaker Playing] 2650 frames (1653 KB), RMS: 4400.6, Speed: 31.1 KB/s
I (781210) MAIN: [KWS] frame=37500 vad=1 rms=0.07739 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.14ms
I (781270) AUDIO_OUT: [Speaker Playing] 2700 frames (1685 KB), RMS: 3179.5, Speed: 31.1 KB/s
I (782200) MAIN: [KWS] frame=37550 vad=1 rms=0.01206 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (782270) AUDIO_OUT: [Speaker Playing] 2750 frames (1716 KB), RMS: 1226.7, Speed: 31.1 KB/s
I (783210) MAIN: [KWS] frame=37600 vad=1 rms=0.01589 score=0.0000 max_score=0.0781 hits=0 cd=0 nn=13.45ms
I (783270) AUDIO_OUT: [Speaker Playing] 2800 frames (1747 KB), RMS: 3431.9, Speed: 31.1 KB/s
I (784200) MAIN: [KWS] frame=37650 vad=1 rms=0.01917 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (784270) AUDIO_OUT: [Speaker Playing] 2850 frames (1778 KB), RMS: 3085.7, Speed: 31.1 KB/s
I (785210) MAIN: [KWS] frame=37700 vad=1 rms=0.14763 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.90ms
I (785270) AUDIO_OUT: [Speaker Playing] 2900 frames (1810 KB), RMS: 1985.7, Speed: 31.1 KB/s
I (785990) vika_ctl: SRAM: free 44 KB, min 26 KB, largest 25 KB
I (786200) MAIN: [KWS] frame=37750 vad=1 rms=0.08169 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (786270) AUDIO_OUT: [Speaker Playing] 2950 frames (1841 KB), RMS: 2926.0, Speed: 31.1 KB/s
I (787210) MAIN: [KWS] frame=37800 vad=1 rms=0.00571 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.86ms
I (787270) AUDIO_OUT: [Speaker Playing] 3000 frames (1872 KB), RMS: 2975.8, Speed: 31.1 KB/s
I (788200) MAIN: [KWS] frame=37850 vad=1 rms=0.03776 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (788270) AUDIO_OUT: [Speaker Playing] 3050 frames (1903 KB), RMS: 2447.8, Speed: 31.1 KB/s
I (789200) MAIN: [KWS] frame=37900 vad=1 rms=0.12186 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.72ms
I (789270) AUDIO_OUT: [Speaker Playing] 3100 frames (1935 KB), RMS: 2143.3, Speed: 31.1 KB/s
I (790200) MAIN: [KWS] frame=37950 vad=1 rms=0.00511 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (790270) AUDIO_OUT: [Speaker Playing] 3150 frames (1966 KB), RMS: 2750.8, Speed: 31.1 KB/s
I (791200) MAIN: [KWS] frame=38000 vad=1 rms=0.01584 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.57ms
I (791270) AUDIO_OUT: [Speaker Playing] 3200 frames (1997 KB), RMS: 3642.2, Speed: 31.1 KB/s
I (792200) MAIN: [KWS] frame=38050 vad=1 rms=0.00749 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.45ms
I (792270) AUDIO_OUT: [Speaker Playing] 3250 frames (2028 KB), RMS: 3882.9, Speed: 31.1 KB/s
I (793210) MAIN: [KWS] frame=38100 vad=1 rms=0.01030 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=12.70ms
I (793270) AUDIO_OUT: [Speaker Playing] 3300 frames (2060 KB), RMS: 2332.0, Speed: 31.1 KB/s
I (794200) MAIN: [KWS] frame=38150 vad=1 rms=0.01058 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.81ms
I (794270) AUDIO_OUT: [Speaker Playing] 3350 frames (2091 KB), RMS: 2269.0, Speed: 31.1 KB/s
I (795200) MAIN: [KWS] frame=38200 vad=1 rms=0.00695 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.22ms
I (795270) AUDIO_OUT: [Speaker Playing] 3400 frames (2122 KB), RMS: 2433.0, Speed: 31.1 KB/s
I (796200) MAIN: [KWS] frame=38250 vad=1 rms=0.06762 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (796270) AUDIO_OUT: [Speaker Playing] 3450 frames (2153 KB), RMS: 3191.9, Speed: 31.1 KB/s
I (797210) MAIN: [KWS] frame=38300 vad=1 rms=0.00930 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=15.48ms
I (797270) AUDIO_OUT: [Speaker Playing] 3500 frames (2185 KB), RMS: 3659.8, Speed: 31.1 KB/s
I (798200) MAIN: [KWS] frame=38350 vad=1 rms=0.05033 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.32ms
I (798270) AUDIO_OUT: [Speaker Playing] 3550 frames (2216 KB), RMS: 2185.3, Speed: 31.1 KB/s
I (799200) MAIN: [KWS] frame=38400 vad=1 rms=0.01665 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (799270) AUDIO_OUT: [Speaker Playing] 3600 frames (2247 KB), RMS: 1672.2, Speed: 31.1 KB/s
I (800200) MAIN: [KWS] frame=38450 vad=1 rms=0.00951 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.66ms
I (800270) AUDIO_OUT: [Speaker Playing] 3650 frames (2278 KB), RMS: 3334.1, Speed: 31.1 KB/s
I (801200) MAIN: [KWS] frame=38500 vad=1 rms=0.13109 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (801270) AUDIO_OUT: [Speaker Playing] 3700 frames (2310 KB), RMS: 3703.6, Speed: 31.1 KB/s
I (802210) MAIN: [KWS] frame=38550 vad=1 rms=0.07745 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.26ms
I (802270) AUDIO_OUT: [Speaker Playing] 3750 frames (2341 KB), RMS: 2575.4, Speed: 31.1 KB/s
I (803200) MAIN: [KWS] frame=38600 vad=1 rms=0.00787 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (803270) AUDIO_OUT: [Speaker Playing] 3800 frames (2372 KB), RMS: 2219.7, Speed: 31.1 KB/s
I (804210) MAIN: [KWS] frame=38650 vad=1 rms=0.00541 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.29ms
I (804270) AUDIO_OUT: [Speaker Playing] 3850 frames (2403 KB), RMS: 4029.9, Speed: 31.1 KB/s
I (805200) MAIN: [KWS] frame=38700 vad=1 rms=0.01951 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.26ms
I (805270) AUDIO_OUT: [Speaker Playing] 3900 frames (2435 KB), RMS: 3467.5, Speed: 31.1 KB/s
I (806210) MAIN: [KWS] frame=38750 vad=1 rms=0.00316 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.43ms
I (806270) AUDIO_OUT: [Speaker Playing] 3950 frames (2466 KB), RMS: 1515.9, Speed: 31.1 KB/s
I (807200) MAIN: [KWS] frame=38800 vad=1 rms=0.00386 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.33ms
I (807270) AUDIO_OUT: [Speaker Playing] 4000 frames (2497 KB), RMS: 2310.7, Speed: 31.1 KB/s
I (808200) MAIN: [KWS] frame=38850 vad=1 rms=0.01507 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (808270) AUDIO_OUT: [Speaker Playing] 4050 frames (2528 KB), RMS: 3314.5, Speed: 31.1 KB/s
I (809200) MAIN: [KWS] frame=38900 vad=1 rms=0.00618 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.36ms
I (809270) AUDIO_OUT: [Speaker Playing] 4100 frames (2560 KB), RMS: 4406.9, Speed: 31.2 KB/s
I (810210) MAIN: [KWS] frame=38950 vad=1 rms=0.00431 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.36ms
I (810270) AUDIO_OUT: [Speaker Playing] 4150 frames (2591 KB), RMS: 752.9, Speed: 31.2 KB/s
I (811210) MAIN: [KWS] frame=39000 vad=1 rms=0.01148 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.79ms
I (811270) AUDIO_OUT: [Speaker Playing] 4200 frames (2622 KB), RMS: 3436.6, Speed: 31.2 KB/s
I (812200) MAIN: [KWS] frame=39050 vad=1 rms=0.01326 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (812270) AUDIO_OUT: [Speaker Playing] 4250 frames (2653 KB), RMS: 2840.1, Speed: 31.2 KB/s
I (813210) MAIN: [KWS] frame=39100 vad=1 rms=0.03538 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.85ms
I (813270) AUDIO_OUT: [Speaker Playing] 4300 frames (2685 KB), RMS: 2809.2, Speed: 31.2 KB/s
I (814210) MAIN: [KWS] frame=39150 vad=1 rms=0.01230 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.10ms
I (814270) AUDIO_OUT: [Speaker Playing] 4350 frames (2716 KB), RMS: 2247.6, Speed: 31.2 KB/s
I (815200) MAIN: [KWS] frame=39200 vad=1 rms=0.01650 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.34ms
I (815270) AUDIO_OUT: [Speaker Playing] 4400 frames (2747 KB), RMS: 3804.9, Speed: 31.2 KB/s
I (816210) MAIN: [KWS] frame=39250 vad=1 rms=0.00551 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.07ms
I (816270) AUDIO_OUT: [Speaker Playing] 4450 frames (2778 KB), RMS: 2262.1, Speed: 31.2 KB/s
I (817200) MAIN: [KWS] frame=39300 vad=1 rms=0.03272 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (817270) AUDIO_OUT: [Speaker Playing] 4500 frames (2810 KB), RMS: 2276.7, Speed: 31.2 KB/s
I (818200) MAIN: [KWS] frame=39350 vad=0 rms=0.00292 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.29ms
I (818270) AUDIO_OUT: [Speaker Playing] 4550 frames (2841 KB), RMS: 3310.4, Speed: 31.2 KB/s
I (819200) MAIN: [KWS] frame=39400 vad=1 rms=0.20825 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.63ms
I (819890) AUDIO_OUT: [Speaker Playing] 4600 frames (2872 KB), RMS: 2202.4, Speed: 31.0 KB/s
I (820210) MAIN: [KWS] frame=39450 vad=1 rms=0.00462 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=9.61ms
I (820790) AUDIO_OUT: [Speaker Playing] 4650 frames (2903 KB), RMS: 2856.7, Speed: 31.0 KB/s
I (821210) MAIN: [KWS] frame=39500 vad=1 rms=0.01193 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=11.90ms
I (821790) AUDIO_OUT: [Speaker Playing] 4700 frames (2934 KB), RMS: 2818.7, Speed: 31.0 KB/s
I (822200) MAIN: [KWS] frame=39550 vad=1 rms=0.01500 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.27ms
I (822790) AUDIO_OUT: [Speaker Playing] 4750 frames (2965 KB), RMS: 3141.7, Speed: 31.0 KB/s
I (823210) MAIN: [KWS] frame=39600 vad=1 rms=0.00314 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.37ms
I (823790) AUDIO_OUT: [Speaker Playing] 4800 frames (2996 KB), RMS: 1329.9, Speed: 31.0 KB/s
I (824200) MAIN: [KWS] frame=39650 vad=1 rms=0.00789 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (824790) AUDIO_OUT: [Speaker Playing] 4850 frames (3028 KB), RMS: 4364.3, Speed: 31.0 KB/s
I (825210) MAIN: [KWS] frame=39700 vad=1 rms=0.16113 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.31ms
I (825790) AUDIO_OUT: [Speaker Playing] 4900 frames (3059 KB), RMS: 3289.4, Speed: 31.0 KB/s
I (826210) MAIN: [KWS] frame=39750 vad=0 rms=0.00276 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=8.44ms
I (826790) AUDIO_OUT: [Speaker Playing] 4950 frames (3090 KB), RMS: 3264.5, Speed: 31.0 KB/s
I (827200) MAIN: [KWS] frame=39800 vad=1 rms=0.01196 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.18ms
I (827790) AUDIO_OUT: [Speaker Playing] 5000 frames (3121 KB), RMS: 2532.5, Speed: 31.0 KB/s
I (828210) MAIN: [KWS] frame=39850 vad=1 rms=0.00543 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.09ms
I (828790) AUDIO_OUT: [Speaker Playing] 5050 frames (3153 KB), RMS: 2421.9, Speed: 31.0 KB/s
I (829200) MAIN: [KWS] frame=39900 vad=1 rms=0.00401 score=0.0000 max_score=0.0039 hits=0 cd=0 nn=6.12ms
I (829790) AUDIO_OUT: [Speaker Playing] 5100 frames (3184 KB), RMS: 2469.0, Speed: 31.0 KB/s
I (830210) MAIN: [KWS] frame=39950 vad=1 rms=0.00597 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=12.64ms
I (830790) AUDIO_OUT: [Speaker Playing] 5150 frames (3215 KB), RMS: 2834.2, Speed: 31.0 KB/s
I (831200) MAIN: [KWS] frame=40000 vad=1 rms=0.00813 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.12ms
I (831790) AUDIO_OUT: [Speaker Playing] 5200 frames (3246 KB), RMS: 1537.1, Speed: 31.0 KB/s
I (832210) MAIN: [KWS] frame=40050 vad=1 rms=0.05369 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=12.34ms
I (832790) AUDIO_OUT: [Speaker Playing] 5250 frames (3278 KB), RMS: 3853.3, Speed: 31.0 KB/s
I (833200) MAIN: [KWS] frame=40100 vad=1 rms=0.03404 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.20ms
I (833790) AUDIO_OUT: [Speaker Playing] 5300 frames (3309 KB), RMS: 2448.9, Speed: 31.0 KB/s
I (834210) MAIN: [KWS] frame=40150 vad=1 rms=0.01282 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=10.03ms
I (834790) AUDIO_OUT: [Speaker Playing] 5350 frames (3340 KB), RMS: 4242.2, Speed: 31.0 KB/s
I (835200) MAIN: [KWS] frame=40200 vad=1 rms=0.01271 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.20ms
I (835790) AUDIO_OUT: [Speaker Playing] 5400 frames (3371 KB), RMS: 1641.6, Speed: 31.0 KB/s
I (836200) MAIN: [KWS] frame=40250 vad=1 rms=0.02000 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.70ms
I (836790) AUDIO_OUT: [Speaker Playing] 5450 frames (3403 KB), RMS: 2524.0, Speed: 31.0 KB/s
I (837200) MAIN: [KWS] frame=40300 vad=1 rms=0.04786 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.18ms
I (837790) AUDIO_OUT: [Speaker Playing] 5500 frames (3434 KB), RMS: 4760.3, Speed: 31.0 KB/s
I (838200) MAIN: [KWS] frame=40350 vad=1 rms=0.02846 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.14ms
I (838790) AUDIO_OUT: [Speaker Playing] 5550 frames (3465 KB), RMS: 3219.6, Speed: 31.0 KB/s
I (839200) MAIN: [KWS] frame=40400 vad=1 rms=0.00818 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.46ms
I (839790) AUDIO_OUT: [Speaker Playing] 5600 frames (3496 KB), RMS: 3815.0, Speed: 31.0 KB/s
I (840200) MAIN: [KWS] frame=40450 vad=1 rms=0.00528 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (840790) AUDIO_OUT: [Speaker Playing] 5650 frames (3528 KB), RMS: 10.2, Speed: 31.0 KB/s
I (841210) MAIN: [KWS] frame=40500 vad=1 rms=0.06847 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.34ms
I (841790) AUDIO_OUT: [Speaker Playing] 5700 frames (3559 KB), RMS: 3784.7, Speed: 31.0 KB/s
I (842200) MAIN: [KWS] frame=40550 vad=1 rms=0.01311 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.16ms
I (842790) AUDIO_OUT: [Speaker Playing] 5750 frames (3590 KB), RMS: 2811.9, Speed: 31.0 KB/s
I (843200) MAIN: [KWS] frame=40600 vad=1 rms=0.12586 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.19ms
I (843790) AUDIO_OUT: [Speaker Playing] 5800 frames (3621 KB), RMS: 3415.2, Speed: 31.0 KB/s
I (844200) MAIN: [KWS] frame=40650 vad=1 rms=0.03999 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.13ms
I (844790) AUDIO_OUT: [Speaker Playing] 5850 frames (3653 KB), RMS: 2599.7, Speed: 31.0 KB/s
I (845200) MAIN: [KWS] frame=40700 vad=1 rms=0.07137 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.17ms
I (845790) AUDIO_OUT: [Speaker Playing] 5900 frames (3684 KB), RMS: 3934.6, Speed: 31.0 KB/s
I (846200) MAIN: [KWS] frame=40750 vad=1 rms=0.00640 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.49ms
I (846300) vika_ctl: SRAM: free 37 KB, min 26 KB, largest 25 KB
I (846790) AUDIO_OUT: [Speaker Playing] 5950 frames (3715 KB), RMS: 1835.7, Speed: 31.0 KB/s
E (847060) vika_be: <- error code=ai_or_output_timeout fatal=1 msg=AI or socket deadline exceeded
E (847070) vika_be: Loi fatal - ket thuc luot
I (847070) AUDIO_OUT: Audio stream ended marked. Draining remaining jitter buffer to speaker...
I (847070) vika_be: <- session_end (status=failed)
I (847070) vika_be: SRAM thap nhat trong luot: 26 KB
I (847090) vika_be: Luot ket thuc, status=failed
I (847200) MAIN: [KWS] frame=40800 vad=1 rms=0.01487 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.15ms
I (847770) AUDIO_OUT: I2S TX channel disabled -> MAX98357A in silent hardware shutdown
I (847770) AUDIO_OUT: ==================================================
I (847770) AUDIO_OUT:    [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!
I (847780) AUDIO_OUT: ==================================================
I (847790) AUDIO_OUT: Total Frames Played   : 5995 frames
I (847790) AUDIO_OUT: Total Bytes Played    : 3833600 bytes (3743.75 KB)
I (847800) AUDIO_OUT: Audio Duration        : 119.80 seconds
I (847800) AUDIO_OUT: Transfer Duration     : 120.68 seconds
I (847810) AUDIO_OUT: Throughput            : 31.0 KB/s
I (847810) AUDIO_OUT: Average Signal RMS    : 2817.0 (Active Voice Sound)
I (847820) AUDIO_OUT: Hardware Status       : MAX98357A I2S TX Working Flawlessly
I (847830) AUDIO_OUT: ==================================================
I (847790) MAIN: [KWS] het pha dang_phat: max_score=0.281 max_rms=0.6557
I (848200) MAIN: [KWS] frame=40850 vad=0 rms=0.00282 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (849200) MAIN: [KWS] frame=40900 vad=1 rms=0.00337 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.05ms
I (850200) MAIN: [KWS] frame=40950 vad=1 rms=0.00528 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.24ms
I (851200) MAIN: [KWS] frame=41000 vad=1 rms=0.00362 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (852200) MAIN: [KWS] frame=41050 vad=1 rms=0.00930 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.35ms
I (853200) MAIN: [KWS] frame=41100 vad=1 rms=0.00335 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.36ms
I (854200) MAIN: [KWS] frame=41150 vad=1 rms=0.00446 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.24ms
I (855200) MAIN: [KWS] frame=41200 vad=1 rms=0.00574 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (856200) MAIN: [KWS] frame=41250 vad=1 rms=0.00391 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.23ms
I (857200) MAIN: [KWS] frame=41300 vad=1 rms=0.00331 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.28ms
I (858210) MAIN: [KWS] frame=41350 vad=0 rms=0.00295 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.20ms
I (859200) MAIN: [KWS] frame=41400 vad=1 rms=0.00383 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (860200) MAIN: [KWS] frame=41450 vad=1 rms=0.00465 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (861200) MAIN: [KWS] frame=41500 vad=1 rms=0.00646 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.30ms
I (862200) MAIN: [KWS] frame=41550 vad=1 rms=0.00305 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.70ms
I (863200) MAIN: [KWS] frame=41600 vad=0 rms=0.00293 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.24ms
I (864200) MAIN: [KWS] frame=41650 vad=1 rms=0.00990 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.26ms
I (865200) MAIN: [KWS] frame=41700 vad=1 rms=0.00314 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=6.25ms
I (866210) MAIN: [KWS] frame=41750 vad=1 rms=0.00832 score=0.0000 max_score=0.0000 hits=0 cd=0 nn=7.91ms