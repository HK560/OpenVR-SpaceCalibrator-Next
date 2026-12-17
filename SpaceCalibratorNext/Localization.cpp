#include "Localization.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>

namespace
{
	constexpr size_t kLanguageCount = static_cast<size_t>(Language::Count);
	constexpr size_t kTextIdCount = static_cast<size_t>(TextId::Count);

	struct LocalizedEntry
	{
		const char *strings[kLanguageCount];
	};

	// 全量翻译表：顺序严格对应 Language 枚举
	// [0:En, 1:ZhCn, 2:ZhTw, 3:Ja, 4:Ko, 5:Es, 6:Fr, 7:De, 8:Ru, 9:Pt, 10:It]
	const LocalizedEntry kTranslations[kTextIdCount] = {
		// TabCalibration
		{ {
			"Space Calibration",
			"空间校准",
			"空間校準",
			"空間キャリブレーション",
			"공간 보정",
			"Calibración espacial",
			"Calibration spatiale",
			"Raumkalibrierung",
			"Калибровка пространства",
			"Calibração espacial",
			"Calibrazione spaziale"
		} },
		// TabAdvanced
		{ {
			"Advanced & Chaperone",
			"高级与边界",
			"進階與邊界",
			"詳細と境界",
			"고급 및 경계",
			"Avanzado y límites",
			"Avancé & Chaperone",
			"Erweitert & Grenzen",
			"Дополнительно и границы",
			"Avançado e limites",
			"Avanzate e confini"
		} },
		// StatusUncalibrated
		{ {
			"Uncalibrated",
			"未校准",
			"未校準",
			"未調整",
			"보정 안 됨",
			"Sin calibrar",
			"Non calibré",
			"Nicht kalibriert",
			"Не калибровано",
			"Não calibrado",
			"Non calibrato"
		} },
		// StatusCalibrating
		{ {
			"Calibrating",
			"正在校准",
			"正在校準",
			"調整中",
			"보정 중",
			"Calibrando",
			"Calibration",
			"Kalibriert",
			"Калибровка",
			"Calibrando",
			"Calibrazione"
		} },
		// StatusRefHmdMissing
		{ {
			"Ref HMD Missing",
			"参考头显未连接",
			"參考頭顯未連接",
			"基準HMD未接続",
			"기준 HMD 미연결",
			"Falta HMD ref.",
			"Casque réf. absent",
			"Ref-HMD fehlt",
			"Нет опорного HMD",
			"HMD ref. ausente",
			"HMD rif. assente"
		} },
		// StatusContinuousActive
		{ {
			"Continuous Active",
			"连续校准中",
			"連續校準中",
			"連続補正中",
			"연속 보정 중",
			"Continuo activo",
			"Continu actif",
			"Dauerhaft aktiv",
			"Непрерывно",
			"Contínuo ativo",
			"Continuo attivo"
		} },
		// StatusCalibrated
		{ {
			"Calibrated",
			"校准已生效",
			"校準已生效",
			"調整適用中",
			"보정 적용됨",
			"Calibrado",
			"Calibré",
			"Kalibriert",
			"Откалибровано",
			"Calibrado",
			"Calibrato"
		} },
		// LangAutoOption
		{ {
			"System (%s)",
			"跟随系统 (%s)",
			"跟隨系統 (%s)",
			"システム (%s)",
			"시스템 (%s)",
			"Sistema (%s)",
			"Système (%s)",
			"System (%s)",
			"Система (%s)",
			"Sistema (%s)",
			"Sistema (%s)"
		} },

		// DeviceTrackingValid
		{ {
			"Valid",
			"正常",
			"正常",
			"正常",
			"정상",
			"Activo",
			"Actif",
			"Aktiv",
			"Норма",
			"Ativo",
			"Attivo"
		} },
		// DeviceTrackingOffline
		{ {
			"Offline",
			"离线",
			"離線",
			"オフライン",
			"오프라인",
			"Sin señal",
			"Hors ligne",
			"Offline",
			"Офлайн",
			"Offline",
			"Offline"
		} },
		// UnknownDevice
		{ {
			"Unknown Device",
			"未知设备",
			"未知裝置",
			"不明なデバイス",
			"알 수 없는 장치",
			"Dispositivo desconocido",
			"Appareil inconnu",
			"Unbekanntes Gerät",
			"Неизвестное устройство",
			"Dispositivo desconhecido",
			"Dispositivo sconosciuto"
		} },
		// Unselected
		{ {
			"Unselected",
			"未选择",
			"未選擇",
			"未選択",
			"선택 안 됨",
			"Sin seleccionar",
			"Non sélectionné",
			"Nicht gewählt",
			"Не выбрано",
			"Não selecionado",
			"Non selezionato"
		} },
		// NotDetected
		{ {
			"Not Detected",
			"未检测到",
			"未偵測到",
			"未検出",
			"감지 안 됨",
			"No detectado",
			"Non détecté",
			"Nicht erkannt",
			"Не обнаружено",
			"Não detectado",
			"Non rilevato"
		} },
		// FlowRefPrefix
		{ {
			"Ref: %s",
			"基准: %s",
			"基準: %s",
			"基準: %s",
			"기준: %s",
			"Ref.: %s",
			"Réf. : %s",
			"Ref.: %s",
			"Опора: %s",
			"Ref.: %s",
			"Rif.: %s"
		} },
		// FlowTargetPrefix
		{ {
			"Target: %s",
			"目标: %s",
			"目標: %s",
			"対象: %s",
			"대상: %s",
			"Destino: %s",
			"Cible : %s",
			"Ziel: %s",
			"Цель: %s",
			"Alvo: %s",
			"Dest.: %s"
		} },
		// FlowAlignTo
		{ {
			"Align to",
			"对齐至",
			"對齊至",
			"に合わせる",
			"정렬",
			"Alinear a",
			"Aligner sur",
			"Ausrichten",
			"Выровнять",
			"Alinhar a",
			"Allinea a"
		} },
		// NoDevicesInSpace
		{ {
			"No devices in this space",
			"当前空间暂无可用设备",
			"目前空間暫無可用裝置",
			"この空間にデバイスがありません",
			"이 공간에 사용 가능한 장치가 없습니다",
			"Sin dispositivos en este espacio",
			"Aucun appareil dans cet espace",
			"Keine Geräte in diesem Bereich",
			"В этом пространстве нет устройств",
			"Sem dispositivos neste espaço",
			"Nessun dispositivo in questo spazio"
		} },
		// RefSpaceCaption
		{ {
			"Reference Space (Fixed)",
			"参考空间（基准不动）",
			"參考空間（基準不動）",
			"基準空間（固定）",
			"기준 공간 (고정)",
			"Espacio de referencia (fijo)",
			"Espace de référence (fixe)",
			"Referenzraum (fest)",
			"Опорное пространство (фикс.)",
			"Espaço de referência (fixo)",
			"Spazio di riferimento (fisso)"
		} },
		// TargetSpaceCaption
		{ {
			"Target Space (Calibrated)",
			"目标空间（将被校准）",
			"目標空間（將被校準）",
			"対象空間（補正側）",
			"대상 공간 (보정됨)",
			"Espacio objetivo (calibrado)",
			"Espace cible (calibré)",
			"Zielraum (kalibriert)",
			"Целевое пространство (калибр.)",
			"Espaço-alvo (calibrado)",
			"Spazio di destinazione (calibrato)"
		} },
		// SelectRefSpace
		{ {
			"Select Reference Space",
			"选择参考空间",
			"選擇參考空間",
			"基準空間を選択",
			"기준 공간 선택",
			"Seleccionar espacio ref.",
			"Choisir espace de réf.",
			"Referenzraum wählen",
			"Выбрать опорное простр.",
			"Selecionar espaço ref.",
			"Seleziona spazio rif."
		} },
		// NoSecondTrackingSpace
		{ {
			"No second tracking space",
			"未检测到第二个追踪空间",
			"未偵測到第二個追蹤空間",
			"2つ目の空間が未検出",
			"두 번째 트래킹 공간 없음",
			"Sin segundo espacio",
			"Aucun second espace",
			"Kein zweiter Raum",
			"Второе пространство не найдено",
			"Sem segundo espaço",
			"Nessun secondo spazio"
		} },
		// NoTrackedDevicesTitle
		{ {
			"No Tracked Devices Detected",
			"未检测到被追踪设备",
			"未偵測到被追蹤裝置",
			"トラッキング対象デバイス未検出",
			"트래킹 장치가 감지되지 않음",
			"No se detectaron dispositivos rastreados",
			"Aucun appareil suivi détecté",
			"Keine getrackten Geräte erkannt",
			"Отслеживаемые устройства не найдены",
			"Nenhum dispositivo rastreado detectado",
			"Nessun dispositivo tracciato rilevato"
		} },
		// NoTrackedDevicesDesc
		{ {
			"Turn on your headset, controllers, or trackers and ensure SteamVR recognizes them.",
			"请先开启头显、手柄或追踪器，并确认 SteamVR 正常识别设备。",
			"請先開啟頭顯、手把或追蹤器，並確認 SteamVR 正常識別裝置。",
			"HMD・コントローラー・トラッカーの電源を入れ、SteamVR が認識しているか確認してください。",
			"헤드셋, 컨트롤러 또는 트래커를 켜고 SteamVR에서 장치가 인식되는지 확인하세요.",
			"Enciende tu visor, mandos o trackers y asegúrate de que SteamVR los reconozca.",
			"Allumez votre casque, contrôleurs ou trackers et vérifiez leur détection dans SteamVR.",
			"Schalten Sie Headset, Controller oder Tracker ein und prüfen Sie die Erkennung in SteamVR.",
			"Включите шлем, контроллеры или трекеры и убедитесь, что SteamVR их видит.",
			"Ligue o headset, controles ou trackers e verifique se o SteamVR os reconhece.",
			"Accendi visore, controller o tracker e verifica che SteamVR li riconosca."
		} },
		// IdentifyButton
		{ {
			"Identify Selected (Haptic / LED)",
			"识别所选设备（振动 / 闪烁）",
			"識別所選裝置（震動 / 閃爍）",
			"選択デバイスを識別（振動 / 点滅）",
			"선택한 장치 식별 (진동 / LED)",
			"Identificar selección (háptica / LED)",
			"Identifier la sélection (haptique / LED)",
			"Auswahl identifizieren (Haptik / LED)",
			"Определить выбранные (вибрация / LED)",
			"Identificar seleção (háptica / LED)",
			"Identifica selezione (aptica / LED)"
		} },
		// IdentifyingButton
		{ {
			"Identifying Devices...",
			"正在识别设备...",
			"正在識別裝置...",
			"デバイスを識別中...",
			"장치 식별 중...",
			"Identificando dispositivos...",
			"Identification des appareils...",
			"Geräte werden identifiziert...",
			"Определение устройств...",
			"Identificando dispositivos...",
			"Identificazione dispositivi..."
		} },
		// BtnRefreshDevices
		{ {
			"Refresh Devices",
			"刷新设备列表",
			"重新整理裝置",
			"デバイス更新",
			"장치 새로고침",
			"Actualizar lista",
			"Actualiser",
			"Geräte aktualisieren",
			"Обновить список",
			"Atualizar lista",
			"Aggiorna lista"
		} },

		// SampleSpeedCaption
		{ {
			"Sampling Speed",
			"采样速度",
			"取樣速度",
			"サンプリング速度",
			"샘플링 속도",
			"Velocidad de muestreo",
			"Vitesse d'échantillonnage",
			"Abtastgeschwindigkeit",
			"Скорость выборки",
			"Velocidade de amostragem",
			"Velocità di campionamento"
		} },
		// SpeedFast
		{ {
			"Fast",
			"快速",
			"快速",
			"高速",
			"빠름",
			"Rápida",
			"Rapide",
			"Schnell",
			"Быстро",
			"Rápida",
			"Veloce"
		} },
		// SpeedSlow
		{ {
			"Slow",
			"慢速",
			"慢速",
			"低速",
			"느림",
			"Lenta",
			"Lente",
			"Langsam",
			"Медленно",
			"Lenta",
			"Lenta"
		} },
		// SpeedVerySlow
		{ {
			"Very Slow",
			"极慢",
			"極慢",
			"超低速",
			"매우 느림",
			"Muy lenta",
			"Très lente",
			"Sehr langsam",
			"Очень медл.",
			"Muito lenta",
			"Molto lenta"
		} },
		// AlgorithmCaption
		{ {
			"Calibration Algorithm",
			"校准算法",
			"校準演算法",
			"キャリブレーション方式",
			"보정 알고리즘",
			"Algoritmo de calibración",
			"Algorithme de calibration",
			"Kalibrierungsalgorithmus",
			"Алгоритм калибровки",
			"Algoritmo de calibração",
			"Algoritmo di calibrazione"
		} },
		// AlgoStandard
		{ {
			"Standard",
			"标准算法",
			"標準演算法",
			"標準",
			"표준",
			"Estándar",
			"Standard",
			"Standard",
			"Стандартный",
			"Padrão",
			"Standard"
		} },
		// AlgoTimeAligned
		{ {
			"Time-Aligned",
			"时间对齐（抗延迟）",
			"時間對齊（抗延遲）",
			"時間同期（遅延補正）",
			"시간 정렬 (지연 보정)",
			"Alineación temporal",
			"Alignement temporel",
			"Zeitabgleich",
			"Синхронизация времени",
			"Alinhamento temporal",
			"Allineamento temporale"
		} },
		// ContinuousCalibrationTitle
		{ {
			"Continuous Calibration",
			"持续校准",
			"持續校準",
			"連続キャリブレーション",
			"연속 보정",
			"Calibración continua",
			"Calibration continue",
			"Dauerkalibrierung",
			"Непрерывная калибровка",
			"Calibração contínua",
			"Calibrazione continua"
		} },
		// ContinuousHintNeedProfile
		{ {
			"Available after one calibration (mount target onto reference)",
			"完成一次校准后可启用（需将目标固定在参考设备上）",
			"完成一次校準後可啟用（需將目標固定在參考裝置上）",
			"初回完了後に有効化可能（対象デバイスを基準側へ固定）",
			"1회 보정 완료 후 활성화 가능 (대상 장치를 기준 장치에 고정)",
			"Disponible tras una calibración (fije el objetivo en la referencia)",
			"Disponible après une calibration (fixez la cible sur la référence)",
			"Nach einer Kalibrierung verfügbar (Ziel an Referenz montieren)",
			"Доступно после первой калибровки (закрепите цель на опоре)",
			"Disponível após uma calibração (fixe o alvo na referência)",
			"Disponibile dopo una calibrazione (fissa il target sul riferimento)"
		} },
		// ContinuousHintSelected
		{ {
			"Selected: click \"Start Continuous Calibration\" below",
			"已选定：点击下方“开始持续校准”进入独立监控界面",
			"已選定：點擊下方「開始持續校準」進入獨立監控介面",
			"選択済み：下の「連続補正を開始」で監視画面へ移行します",
			"선택됨: 아래 \"연속 보정 시작\"을 눌러 모니터를 엽니다",
			"Seleccionado: pulse \"Iniciar calibración continua\" abajo",
			"Sélectionné : cliquez sur « Démarrer calibration continue »",
			"Gewählt: Unten auf „Dauerkalibrierung starten“ klicken",
			"Выбрано: нажмите «Запустить непрерывную калибровку» ниже",
			"Selecionado: clique em \"Iniciar calibração contínua\" abaixo",
			"Selezionato: clicca \"Avvia calibrazione continua\" in basso"
		} },
		// ContinuousHintDefault
		{ {
			"Enable and click below for background drift refinement",
			"勾选后点击下方按钮，将进入后台持续漂移精修模式",
			"勾選後點擊下方按鈕，將進入背景持續漂移精修模式",
			"有効にして開始するとバックグラウンドでドリフトを連続補正します",
			"켜고 아래 버튼을 누르면 백그라운드에서 드리프트를 연속 보정합니다",
			"Actívelo y pulse abajo para corregir la deriva en segundo plano",
			"Activez et démarrez pour affiner la dérive en arrière-plan",
			"Aktivieren und unten starten für Driftkorrektur im Hintergrund",
			"Включите и нажмите ниже для фоновой коррекции дрейфа",
			"Ative e clique abaixo para refinar o desvio em segundo plano",
			"Attiva e clicca in basso per correggere la deriva in background"
		} },
		// BtnCalibrating
		{ {
			"Calibrating...",
			"正在校准...",
			"正在校準...",
			"調整中...",
			"보정 중...",
			"Calibrando...",
			"Calibration...",
			"Kalibriert...",
			"Калибровка...",
			"Calibrando...",
			"Calibrazione..."
		} },
		// BtnStartContinuous
		{ {
			"Start Continuous Calibration",
			"开始持续校准",
			"開始持續校準",
			"連続補正を開始",
			"연속 보정 시작",
			"Iniciar calibración continua",
			"Démarrer calibration continue",
			"Dauerkalibrierung starten",
			"Запустить непрерывную калибровку",
			"Iniciar calibração contínua",
			"Avvia calibrazione continua"
		} },
		// BtnStartCalibration
		{ {
			"Start Calibration",
			"开始空间校准",
			"開始空間校準",
			"キャリブレーション開始",
			"공간 보정 시작",
			"Iniciar calibración",
			"Démarrer la calibration",
			"Kalibrierung starten",
			"Начать калибровку",
			"Iniciar calibração",
			"Avvia calibrazione"
		} },
		// ReadyHintSelectDevices
		{ {
			"Ensure both tracking spaces are connected and devices selected",
			"请先确保两个追踪空间均已连接并选中设备",
			"請先確保兩個追蹤空間均已連線並選取裝置",
			"両方の空間が接続され、デバイスが選択されている必要があります",
			"두 트래킹 공간이 연결되고 장치가 선택되었는지 확인하세요",
			"Asegúrese de conectar ambos espacios y seleccionar dispositivos",
			"Connectez les deux espaces et sélectionnez les appareils",
			"Beide Räume verbinden und Geräte auswählen",
			"Подключите оба пространства и выберите устройства",
			"Conecte ambos os espaços e selecione os dispositivos",
			"Collega entrambi gli spazi e seleziona i dispositivi"
		} },

		// GuideStep1
		{ {
			"1. Hold Together",
			"1. 紧贴设备",
			"1. 緊貼裝置",
			"1. 密着保持",
			"1. 장치 밀착",
			"1. Juntar",
			"1. Maintenir",
			"1. Zusammen",
			"1. Свести",
			"1. Juntar",
			"1. Unire"
		} },
		// GuideStep2
		{ {
			"2. Slow Figure-8",
			"2. 慢画 8 字",
			"2. 慢畫 8 字",
			"2. ゆっくり8の字",
			"2. 천천히 8자",
			"2. 8 lento",
			"2. 8 lent",
			"2. Langsame 8",
			"2. Медл. 8-ка",
			"2. 8 lento",
			"2. 8 lento"
		} },
		// GuideStep3
		{ {
			"3. Auto Align",
			"3. 自动对齐",
			"3. 自動對齊",
			"3. 自動整列",
			"3. 자동 정렬",
			"3. Autoalinear",
			"3. Aligner",
			"3. Ausrichten",
			"3. Готово",
			"3. Alinhar",
			"3. Allinea"
		} },
		// LastQualityCaption
		{ {
			"Last Calibration Quality",
			"上次校准质量",
			"上次校準品質",
			"前回の補正品質",
			"최근 보정 품질",
			"Calidad de la última calibración",
			"Qualité de la dernière calibration",
			"Letzte Kalibrierungsqualität",
			"Качество последней калибровки",
			"Qualidade da última calibração",
			"Qualità ultima calibrazione"
		} },
		// MetricRotationRms
		{ {
			"Rotation RMS",
			"旋转残差",
			"旋轉殘差",
			"回転残差",
			"회전 오차",
			"RMS rotación",
			"RMS rotation",
			"Rotation-RMS",
			"СКО вращения",
			"RMS rotação",
			"RMS rotazione"
		} },
		// MetricPositionRms
		{ {
			"Position RMS",
			"位置残差",
			"位置殘差",
			"位置残差",
			"위치 오차",
			"RMS posición",
			"RMS position",
			"Position-RMS",
			"СКО позиции",
			"RMS posição",
			"RMS posizione"
		} },
		// MetricInlierRatio
		{ {
			"Inlier Ratio",
			"内点比例",
			"內點比例",
			"インライア率",
			"인라이어 비율",
			"Tasa inliers",
			"Taux inliers",
			"Inlier-Anteil",
			"Доля инлаеров",
			"Taxa inliers",
			"Quota inlier"
		} },
		// TimeAlignedDelayCorrected
		{ {
			"Time-Aligned: Target lag %.1f ms corrected",
			"时间对齐：目标延迟 %.1f ms 已校正",
			"時間對齊：目標延遲 %.1f ms 已校正",
			"時間同期：対象遅延 %.1f ms を補正済み",
			"시간 정렬: 대상 지연 %.1f ms 보정됨",
			"Alineación temporal: retardo de %.1f ms corregido",
			"Alignement temporel : retard de %.1f ms corrigé",
			"Zeitabgleich: Zielverzögerung %.1f ms korrigiert",
			"Синхронизация: задержка цели %.1f мс учтена",
			"Alinhamento temporal: atraso de %.1f ms corrigido",
			"Allineamento temporale: ritardo %.1f ms corretto"
		} },
		// TimeAlignedLeadCorrected
		{ {
			"Time-Aligned: Target lead %.1f ms corrected",
			"时间对齐：目标超前 %.1f ms 已校正",
			"時間對齊：目標超前 %.1f ms 已校正",
			"時間同期：対象先行 %.1f ms を補正済み",
			"시간 정렬: 대상 선행 %.1f ms 보정됨",
			"Alineación temporal: adelanto de %.1f ms corregido",
			"Alignement temporel : avance de %.1f ms corrigée",
			"Zeitabgleich: Zielvorlauf %.1f ms korrigiert",
			"Синхронизация: опережение цели %.1f мс учтено",
			"Alinhamento temporal: avanço de %.1f ms corrigido",
			"Allineamento temporale: anticipo %.1f ms corretto"
		} },
		// LastFailureCaption
		{ {
			"Last Calibration Failed",
			"上次校准失败",
			"上次校準失敗",
			"前回の失敗",
			"최근 보정 실패",
			"Última calibración fallida",
			"Échec de la dernière calibration",
			"Letzte Kalibrierung fehlgeschlagen",
			"Сбой последней калибровки",
			"Última calibração falhou",
			"Ultima calibrazione fallita"
		} },

		// ManualEditTitle
		{ {
			"Manual Adjustments",
			"手动参数微调",
			"手動參數微調",
			"手動微調整",
			"수동 매개변수 조정",
			"Ajustes manuales",
			"Ajustements manuels",
			"Manuelle Anpassung",
			"Ручная настройка",
			"Ajustes manuais",
			"Regolazioni manuali"
		} },
		// ManualEditSubtitle
		{ {
			"Fine-tune rotation, translation, and scale (deg / cm)",
			"微调旋转、位移与缩放参数（单位：度 / 厘米）",
			"微調旋轉、位移與縮放參數（單位：度 / 公分）",
			"回転・移動・スケールを微調整（単位：度 / cm）",
			"회전, 이동 및 배율 미세 조정 (단위: 도 / cm)",
			"Ajuste rotación, traslación y escala (grados / cm)",
			"Affinez rotation, translation et échelle (deg / cm)",
			"Rotation, Versatz und Skalierung feinjustieren (Grad / cm)",
			"Точная настройка поворота, сдвига и масштаба (град. / см)",
			"Ajuste fino de rotação, translação e escala (graus / cm)",
			"Regola rotazione, traslazione e scala (gradi / cm)"
		} },
		// ManualEditNeedProfile
		{ {
			"Complete a calibration first to edit parameters",
			"完成一次校准后可在此微调参数",
			"完成一次校準後可在此微調參數",
			"キャリブレーション完了後に編集できます",
			"보정을 1회 완료한 후 매개변수를 조정할 수 있습니다",
			"Complete una calibración para editar parámetros",
			"Effectuez d'abord une calibration pour modifier",
			"Zuerst Kalibrierung abschließen, um Werte zu ändern",
			"Сначала завершите калибровку для правки параметров",
			"Conclua uma calibração para editar parâmetros",
			"Completa una calibrazione per modificare i parametri"
		} },
		// YawLabelDeg
		{ {
			"Yaw (°)",
			"偏航角 (°)",
			"偏航角 (°)",
			"ヨー (°)",
			"요 (°)",
			"Guiñada (°)",
			"Lacet (°)",
			"Gieren (°)",
			"Рыскание (°)",
			"Guinada (°)",
			"Imbardata (°)"
		} },
		// PitchLabelDeg
		{ {
			"Pitch (°)",
			"俯仰角 (°)",
			"俯仰角 (°)",
			"ピッチ (°)",
			"피치 (°)",
			"Cabeceo (°)",
			"Tangage (°)",
			"Nicken (°)",
			"Тангаж (°)",
			"Arfagem (°)",
			"Beccheggio (°)"
		} },
		// RollLabelDeg
		{ {
			"Roll (°)",
			"翻滚角 (°)",
			"翻滾角 (°)",
			"ロール (°)",
			"롤 (°)",
			"Alabeo (°)",
			"Roulis (°)",
			"Rollen (°)",
			"Крен (°)",
			"Rolagem (°)",
			"Rollio (°)"
		} },
		// GimbalLockWarning
		{ {
			"Yaw near 90°: Euler angle editing may become unstable",
			"偏航角接近 90°，欧拉角编辑可能不稳定",
			"偏航角接近 90°，尤拉角編輯可能不穩定",
			"ヨー角が 90° 付近のためオイラー角編集が不安定になる場合があります",
			"요 각도가 90°에 가까워 오일러 각 편집이 불안정할 수 있습니다",
			"Guiñada cerca de 90°: edición de ángulos de Euler inestable",
			"Lacet proche de 90° : édition d'Euler potentiellement instable",
			"Gieren nahe 90°: Euler-Bearbeitung kann instabil werden",
			"Рыскание около 90°: правка углов Эйлера может быть нестабильной",
			"Guinada perto de 90°: edição de Euler pode ficar instável",
			"Imbardata vicino a 90°: modifica angoli di Eulero instabile"
		} },
		// OffsetXLabel
		{ {
			"X Offset",
			"X 偏移",
			"X 位移",
			"X オフセット",
			"X 오프셋",
			"Desplaz. X",
			"Décalage X",
			"X-Versatz",
			"Сдвиг X",
			"Desloc. X",
			"Scost. X"
		} },
		// OffsetYLabel
		{ {
			"Y Offset",
			"Y 偏移",
			"Y 位移",
			"Y オフセット",
			"Y 오프셋",
			"Desplaz. Y",
			"Décalage Y",
			"Y-Versatz",
			"Сдвиг Y",
			"Desloc. Y",
			"Scost. Y"
		} },
		// OffsetZLabel
		{ {
			"Z Offset",
			"Z 偏移",
			"Z 位移",
			"Z オフセット",
			"Z 오프셋",
			"Desplaz. Z",
			"Décalage Z",
			"Z-Versatz",
			"Сдвиг Z",
			"Desloc. Z",
			"Scost. Z"
		} },
		// ScaleLabel
		{ {
			"Scale",
			"缩放比例",
			"縮放比例",
			"スケール",
			"배율",
			"Escala",
			"Échelle",
			"Skalierung",
			"Масштаб",
			"Escala",
			"Scala"
		} },
		// BtnSaveChanges
		{ {
			"Save Changes",
			"保存修改",
			"儲存變更",
			"変更を保存",
			"변경 저장",
			"Guardar cambios",
			"Enregistrer",
			"Speichern",
			"Сохранить",
			"Salvar alterações",
			"Salva modifiche"
		} },
		// BtnRevert
		{ {
			"Revert",
			"还原",
			"還原",
			"元に戻す",
			"되돌리기",
			"Revertir",
			"Rétablir",
			"Zurücksetzen",
			"Отменить",
			"Reverter",
			"Ripristina"
		} },
		// ChaperoneTitle
		{ {
			"Chaperone Bounds",
			"房间边界",
			"房間邊界",
			"プレイスペース境界",
			"보호 구역 경계",
			"Límites Chaperone",
			"Limites Chaperone",
			"Chaperone-Grenzen",
			"Границы Chaperone",
			"Limites Chaperone",
			"Confini Chaperone"
		} },
		// ChaperoneSubtitle
		{ {
			"Back up and restore play space bounds after geometry resets",
			"备份并在空间重置后快速恢复游玩边界",
			"備份並在空間重設後快速恢復遊玩邊界",
			"空間リセット時にプレイエリア境界をバックアップ・復元します",
			"공간 재설정 후 플레이 영역 경계를 백업 및 복원합니다",
			"Respalda y restaura los límites tras reinicios de geometría",
			"Sauvegarde et restaure l'aire de jeu après réinitialisation",
			"Spielfeldgrenzen nach Zurücksetzen sichern und wiederherstellen",
			"Резервная копия и восстановление границ игровой зоны",
			"Faça backup e restaure limites após redefinição da geometria",
			"Salva e ripristina i confini dopo il reset della geometria"
		} },
		// BtnCopyChaperone
		{ {
			"Copy Current Bounds to Profile",
			"复制当前房间边界到配置",
			"複製目前房間邊界到設定",
			"現在の境界をプロファイルへコピー",
			"현재 경계를 프로필로 복사",
			"Copiar límites actuales al perfil",
			"Copier les limites dans le profil",
			"Aktuelle Grenzen in Profil kopieren",
			"Копировать текущие границы в профиль",
			"Copiar limites atuais para o perfil",
			"Copia confini attuali nel profilo"
		} },
		// BtnPasteChaperone
		{ {
			"Paste Bounds Now",
			"立即粘贴房间边界",
			"立即貼上房間邊界",
			"今すぐ境界を適用",
			"지금 경계 붙여넣기",
			"Aplicar límites ahora",
			"Appliquer les limites",
			"Grenzen jetzt anwenden",
			"Применить границы сейчас",
			"Colar limites agora",
			"Applica confini ora"
		} },
		// AutoApplyChaperone
		{ {
			"Auto-paste bounds on geometry reset",
			"几何重置时自动粘贴房间边界",
			"幾何重設時自動貼上房間邊界",
			"ジオメトリ初期化時に自動で境界を適用",
			"지오메트리 재설정 시 경계 자동 적용",
			"Aplicar límites al reiniciar geometría",
			"Réappliquer les limites automatiquement",
			"Grenzen bei Reset automatisch anwenden",
			"Автовосстановление границ при сбросе",
			"Colar limites automaticamente ao redefinir",
			"Riapplica confini al reset geometria"
		} },
		// NoSavedChaperone
		{ {
			"No chaperone snapshot saved yet",
			"尚未保存房间边界快照",
			"尚未儲存房間邊界快照",
			"境界スナップショットはまだ保存されていません",
			"저장된 경계 스냅샷이 없습니다",
			"Aún no hay copia de límites guardada",
			"Aucune capture de limites enregistrée",
			"Noch keine Grenzen gespeichert",
			"Снимок границ ещё не сохранён",
			"Nenhum instantâneo de limites salvo",
			"Nessuno snapshot dei confini salvato"
		} },
		// MaintenanceTitle
		{ {
			"Profile Maintenance",
			"配置维护",
			"設定維護",
			"プロファイル管理",
			"프로필 관리",
			"Mantenimiento del perfil",
			"Gestion du profil",
			"Profilverwaltung",
			"Управление профилем",
			"Manutenção do perfil",
			"Gestione profilo"
		} },
		// MaintenanceSubtitle
		{ {
			"Reset saved spatial alignment and continuous calibration binding",
			"清除后将重置当前空间对齐参数与连续校准绑定",
			"清除後將重設目前空間對齊參數與連續校準綁定",
			"現在の空間整列パラメータと連続補正バインドをリセットします",
			"저장된 공간 정렬 매개변수와 연속 보정 바인딩을 초기화합니다",
			"Restablece la alineación espacial y el enlace continuo",
			"Réinitialise l'alignement spatial et le suivi continu",
			"Gespeicherte Ausrichtung und Dauerbindung zurücksetzen",
			"Сброс сохранённой калибровки и привязки непрерывного режима",
			"Redefine o alinhamento espacial e o vínculo contínuo",
			"Reimposta allineamento spaziale e associazione continua"
		} },
		// RememberLastDevicesTitle
		{ {
			"Remember Last Calibrated Devices",
			"记忆上次校准的设备",
			"記憶上次校準的裝置",
			"前回の補正デバイスを記憶",
			"최근 보정 장치 기억",
			"Recordar últimos dispositivos",
			"Mémoriser les derniers appareils",
			"Letzte Geräte merken",
			"Запоминать прошлые устройства",
			"Lembrar últimos dispositivos",
			"Ricorda ultimi dispositivi"
		} },
		// RememberLastDevicesHint
		{ {
			"Automatically select the last calibrated devices on startup and device list refresh (leave unselected if not found)",
			"开启后，软件启动及刷新设备列表时自动选中上次校准的设备；未找到对应设备时保持不选",
			"開啟後，軟體啟動及重新整理裝置列表時自動選取上次校準的裝置；未找到對應裝置時保持不選",
			"起動時や更新時に前回補正したデバイスを自動選択します（見つからない場合は未選択）",
			"시작 및 목록 새로고침 시 마지막으로 보정한 장치를 자동 선택합니다 (없으면 미선택)",
			"Selecciona automáticamente los últimos dispositivos al iniciar o actualizar (vacío si no se encuentran)",
			"Sélectionne automatiquement les derniers appareils au démarrage et à l'actualisation (vide si absents)",
			"Wählt zuletzt kalibrierte Geräte beim Start und Aktualisieren automatisch aus (leer, falls nicht gefunden)",
			"Автовыбор последних откалиброванных устройств при запуске и обновлении (пусто, если не найдены)",
			"Seleciona automaticamente os últimos dispositivos ao iniciar ou atualizar (vazio se não encontrados)",
			"Seleziona automaticamente gli ultimi dispositivi all'avvio e all'aggiornamento (vuoto se assenti)"
		} },
		// BtnClearCalibration
		{ {
			"Clear Calibration",
			"清除校准配置",
			"清除校準設定",
			"設定をクリア",
			"보정 초기화",
			"Borrar calibración",
			"Effacer la calibration",
			"Kalibrierung löschen",
			"Сбросить калибровку",
			"Limpar calibração",
			"Cancella calibrazione"
		} },
		// BtnConfirmClear
		{ {
			"Click Again to Confirm",
			"再次点击确认清除",
			"再次點擊確認清除",
			"もう一度クリックして確定",
			"한 번 더 클릭하여 확인",
			"Pulse de nuevo para confirmar",
			"Cliquez encore pour confirmer",
			"Zum Bestätigen erneut klicken",
			"Нажмите ещё раз для сброса",
			"Clique novamente para confirmar",
			"Clicca di nuovo per confermare"
		} },

		// ModalCalibratingTitle
		{ {
			"Calibrating · %s",
			"正在校准 · %s",
			"正在校準 · %s",
			"キャリブレーション中 · %s",
			"보정 중 · %s",
			"Calibrando · %s",
			"Calibration · %s",
			"Kalibrierung · %s",
			"Калибровка · %s",
			"Calibrando · %s",
			"Calibrazione · %s"
		} },
		// ModalCompletedTitle
		{ {
			"Calibration Complete · %s",
			"校准完成 · %s",
			"校準完成 · %s",
			"キャリブレーション完了 · %s",
			"보정 완료 · %s",
			"Calibración completa · %s",
			"Calibration terminée · %s",
			"Kalibrierung fertig · %s",
			"Калибровка завершена · %s",
			"Calibração concluída · %s",
			"Calibrazione completata · %s"
		} },
		// ModalIncompleteTitle
		{ {
			"Calibration Incomplete · %s",
			"校准未完成 · %s",
			"校準未完成 · %s",
			"キャリブレーション未完了 · %s",
			"보정 미완료 · %s",
			"Calibración incompleta · %s",
			"Calibration incomplète · %s",
			"Kalibrierung unvollständig · %s",
			"Калибровка не завершена · %s",
			"Calibração incompleta · %s",
			"Calibrazione incompleta · %s"
		} },
		// TagReference
		{ {
			"Ref",
			"参考",
			"參考",
			"基準",
			"기준",
			"Ref.",
			"Réf.",
			"Ref.",
			"Опора",
			"Ref.",
			"Rif."
		} },
		// TagTarget
		{ {
			"Target",
			"目标",
			"目標",
			"対象",
			"대상",
			"Objetivo",
			"Cible",
			"Ziel",
			"Цель",
			"Alvo",
			"Target"
		} },
		// DefaultGuidanceTitle
		{ {
			"Preparing Calibration",
			"准备校准",
			"準備校準",
			"準備中",
			"보정 준비 중",
			"Preparando calibración",
			"Préparation",
			"Kalibrierung wird vorbereitet",
			"Подготовка к калибровке",
			"Preparando calibração",
			"Preparazione calibrazione"
		} },
		// DefaultGuidanceDetail
		{ {
			"Move slowly in a 3D figure-8 motion",
			"请缓慢匀速立体画 8 字",
			"請緩慢均速立體畫 8 字",
			"ゆっくり一定速度で立体的な8の字を描いてください",
			"천천히 일정한 속도로 입체 8자 모양을 그려주세요",
			"Mueva despacio trazando un 8 en 3D",
			"Décrivez lentement un 8 en 3D",
			"Langsam in einer 3D-Acht bewegen",
			"Медленно и плавно описывайте 3D-восьмёрку",
			"Mova devagar em um 8 em 3D",
			"Muovi lentamente disegnando un 8 in 3D"
		} },
		// ValidSamplesCaption
		{ {
			"Valid Samples",
			"有效样本",
			"有效樣本",
			"有効サンプル",
			"유효 샘플",
			"Muestras válidas",
			"Échantillons valides",
			"Gültige Samples",
			"Годные выборки",
			"Amostras válidas",
			"Campioni validi"
		} },
		// LiveAngularSpeedCaption
		{ {
			"Angular Speed",
			"实时转动速度",
			"即時轉動速度",
			"回転速度",
			"실시간 회전 속도",
			"Velocidad angular",
			"Vitesse angulaire",
			"Winkelgeschw.",
			"Угловая скорость",
			"Velocidade angular",
			"Velocità angolare"
		} },
		// SpeedStateGood
		{ {
			"Ideal",
			"理想",
			"理想",
			"適正",
			"적정",
			"Ideal",
			"Idéal",
			"Ideal",
			"Норма",
			"Ideal",
			"Ideale"
		} },
		// SpeedStateTooFast
		{ {
			"Too Fast",
			"过快",
			"過快",
			"速すぎ",
			"너무 빠름",
			"Muy rápido",
			"Trop vite",
			"Zu schnell",
			"Слишком быстро",
			"Muito rápido",
			"Troppo veloce"
		} },
		// SpeedStateTooSlow
		{ {
			"Too Slow",
			"过慢",
			"過慢",
			"遅すぎ",
			"너무 느림",
			"Muy lento",
			"Trop lent",
			"Zu langsam",
			"Слишком медл.",
			"Muito lento",
			"Troppo lento"
		} },
		// SpeedStateIdle
		{ {
			"Idle",
			"待机",
			"待機",
			"待機",
			"대기",
			"Inactivo",
			"Inactif",
			"Ruhend",
			"Ожидание",
			"Ocioso",
			"Inattivo"
		} },
		// SpeedGaugeIdealZone
		{ {
			"Ideal Zone",
			"理想区间",
			"理想區間",
			"適正範囲",
			"적정 구간",
			"Zona ideal",
			"Zone idéale",
			"Idealbereich",
			"Оптимально",
			"Zona ideal",
			"Zona ideale"
		} },
		// OrientationCoverageCaption
		{ {
			"Orientation Coverage",
			"姿态方向覆盖",
			"姿態方向覆蓋",
			"姿勢カバレッジ",
			"자세 방향 커버리지",
			"Cobertura angular",
			"Couverture angulaire",
			"Orientierungsabdeckung",
			"Охват ориентации",
			"Cobertura angular",
			"Copertura angolare"
		} },
		// CoveragePending
		{ {
			"Waiting",
			"待采集",
			"待採集",
			"待機中",
			"대기 중",
			"Esperando",
			"En attente",
			"Wartend",
			"Ожидание",
			"Aguardando",
			"In attesa"
		} },
		// CoverageSufficient
		{ {
			"Sufficient",
			"已达标",
			"已達標",
			"十分",
			"충분함",
			"Suficiente",
			"Suffisante",
			"Ausreichend",
			"Достаточно",
			"Suficiente",
			"Sufficiente"
		} },
		// CoverageProgressFmt
		{ {
			"In Progress %.0f%%",
			"进行中 %.0f%%",
			"進行中 %.0f%%",
			"進行中 %.0f%%",
			"진행 중 %.0f%%",
			"En curso %.0f%%",
			"En cours %.0f%%",
			"Fortschritt %.0f%%",
			"Сбор %.0f%%",
			"Em curso %.0f%%",
			"In corso %.0f%%"
		} },
		// CalibrationResultsCaption
		{ {
			"Calibration Metrics",
			"校准结果指标",
			"校準結果指標",
			"結果指標",
			"보정 결과 지표",
			"Métricas de calibración",
			"Mesures de calibration",
			"Kalibrierungsmetriken",
			"Метрики калибровки",
			"Métricas da calibração",
			"Metriche di calibrazione"
		} },
		// ValidInliersCaption
		{ {
			"Valid Inliers",
			"有效内点样本",
			"有效內點樣本",
			"有効インライア",
			"유효 인라이어",
			"Inliers válidos",
			"Inliers valides",
			"Gültige Inlier",
			"Годные инлаеры",
			"Inliers válidos",
			"Inlier validi"
		} },
		// TemporalOffsetCaption
		{ {
			"Time Offset",
			"时间延迟对齐",
			"時間延遲對齊",
			"時間オフセット",
			"시간 오프셋",
			"Desfase temporal",
			"Décalage temporel",
			"Zeitversatz",
			"Сдвиг времени",
			"Desvio temporal",
			"Offset temporale"
		} },
		// CalibrationFailedCaption
		{ {
			"Calibration Failed",
			"校准未能完成",
			"校準未能完成",
			"キャリブレーション失敗",
			"보정 실패",
			"Calibración fallida",
			"Échec de la calibration",
			"Kalibrierung fehlgeschlagen",
			"Ошибка калибровки",
			"Falha na calibração",
			"Calibrazione fallita"
		} },
		// CalibrationFailedFallback
		{ {
			"Ensure stable tracking on both devices and retry",
			"请确保设备稳定追踪并重试",
			"請確保裝置穩定追蹤並重試",
			"両デバイスの安定したトラッキングを確認して再試行してください",
			"양쪽 장치의 안정적인 트래킹을 확인한 후 다시 시도하세요",
			"Asegure un seguimiento estable en ambos dispositivos y reintente",
			"Vérifiez la stabilité du suivi des deux appareils et réessayez",
			"Stabiles Tracking beider Geräte sicherstellen und wiederholen",
			"Обеспечьте стабильный трекинг обоих устройств и повторите",
			"Garanta rastreamento estável em ambos os dispositivos e tente de novo",
			"Assicura tracciamento stabile su entrambi i dispositivi e riprova"
		} },
		// DetailLog
		{ {
			"Detailed Log",
			"详细日志",
			"詳細日誌",
			"詳細ログ",
			"상세 로그",
			"Registro detallado",
			"Journal détaillé",
			"Detailliertes Protokoll",
			"Подробный журнал",
			"Registro detalhado",
			"Log dettagliato"
		} },
		// BtnCancelCalibration
		{ {
			"Cancel Calibration",
			"取消校准",
			"取消校準",
			"キャンセル",
			"보정 취소",
			"Cancelar calibración",
			"Annuler la calibration",
			"Kalibrierung abbrechen",
			"Отменить калибровку",
			"Cancelar calibração",
			"Annulla calibrazione"
		} },
		// BtnRetryCalibration
		{ {
			"Retry Calibration",
			"重新校准",
			"重新校準",
			"再試行",
			"다시 보정",
			"Reintentar",
			"Réessayer",
			"Wiederholen",
			"Повторить",
			"Tentar novamente",
			"Riprova"
		} },
		// BtnClose
		{ {
			"Close",
			"关闭",
			"關閉",
			"閉じる",
			"닫기",
			"Cerrar",
			"Fermer",
			"Schließen",
			"Закрыть",
			"Fechar",
			"Chiudi"
		} },
		// BtnDone
		{ {
			"Done",
			"完成",
			"完成",
			"完了",
			"완료",
			"Listo",
			"Terminer",
			"Fertig",
			"Готово",
			"Concluir",
			"Fine"
		} },

		// FooterOverlayHint
		{ {
			"Close VR dashboard to use mouse",
			"关闭 VR 面板后可使用鼠标",
			"關閉 VR 面板後可使用滑鼠",
			"VRダッシュボードを閉じるとマウスを使用できます",
			"VR 대시보드를 닫으면 마우스를 사용할 수 있습니다",
			"Cierra el panel VR para usar el ratón",
			"Fermez le tableau VR pour utiliser la souris",
			"VR-Dashboard schließen, um die Maus zu nutzen",
			"Закройте панель VR для управления мышью",
			"Feche o painel VR para usar o mouse",
			"Chiudi la dashboard VR per usare il mouse"
		} },
		// FooterPreviewHint
		{ {
			"Offline Preview Mode",
			"离线预览模式",
			"離線預覽模式",
			"オフラインプレビュー",
			"오프라인 미리보기",
			"Vista previa sin conexión",
			"Aperçu hors ligne",
			"Offline-Vorschau",
			"Автономный предпросмотр",
			"Pré-visualização offline",
			"Anteprima offline"
		} },
		// PreviewStateLabel
		{ {
			"Preview:",
			"预览状态:",
			"預覽狀態:",
			"プレビュー:",
			"미리보기:",
			"Vista:",
			"Aperçu :",
			"Vorschau:",
			"Макет:",
			"Prévia:",
			"Anteprima:"
		} },
		// PreviewUncalibrated
		{ {
			"Uncalibrated",
			"未校准",
			"未校準",
			"未調整",
			"미보정",
			"Sin calibrar",
			"Non calibré",
			"Unkalibriert",
			"Не калибр.",
			"Sem calibrar",
			"Non calibrato"
		} },
		// PreviewCalibrated
		{ {
			"Calibrated",
			"已校准",
			"已校準",
			"調整済み",
			"보정됨",
			"Calibrado",
			"Calibré",
			"Kalibriert",
			"Калибр.",
			"Calibrado",
			"Calibrato"
		} },
		// PreviewCalibratingGood
		{ {
			"Calibrating (Good)",
			"校准中(良好)",
			"校準中(良好)",
			"調整中(良好)",
			"보정 중(양호)",
			"Calibrando (Bien)",
			"Calib. (Bon)",
			"Kalib. (Gut)",
			"Калибр. (ОК)",
			"Calib. (Bom)",
			"Calib. (OK)"
		} },
		// PreviewCalibratingTooFast
		{ {
			"Calibrating (Fast)",
			"校准中(过快)",
			"校準中(過快)",
			"調整中(速すぎ)",
			"보정 중(빠름)",
			"Calibrando (Rápido)",
			"Calib. (Vite)",
			"Kalib. (Schnell)",
			"Калибр. (Быстро)",
			"Calib. (Rápido)",
			"Calib. (Veloce)"
		} },
		// PreviewCalibratingNeedAngles
		{ {
			"Calibrating (Planar)",
			"校准中(单平面)",
			"校準中(單平面)",
			"調整中(単一平面)",
			"보정 중(단일 평면)",
			"Calibrando (Plano)",
			"Calib. (Plan)",
			"Kalib. (Flach)",
			"Калибр. (Угол)",
			"Calib. (Plano)",
			"Calib. (Piano)"
		} },
		// PreviewCalibratingTrackingLost
		{ {
			"Calibrating (Lost)",
			"校准中(丢追踪)",
			"校準中(丟追蹤)",
			"調整中(ロスト)",
			"보정 중(추적 끊김)",
			"Calibrando (Perdido)",
			"Calib. (Perdu)",
			"Kalib. (Verloren)",
			"Калибр. (Потеря)",
			"Calib. (Perdido)",
			"Calib. (Perso)"
		} },
		// PreviewCalibratedModal
		{ {
			"Complete",
			"校准完成",
			"校準完成",
			"完了",
			"완료",
			"Listo",
			"Terminé",
			"Fertig",
			"Готово",
			"Concluído",
			"Completato"
		} },
		// PreviewContinuousRunning
		{ {
			"Continuous (Run)",
			"持续校准(运行)",
			"持續校準(運行)",
			"連続補正(稼働)",
			"연속 보정(실행)",
			"Continuo (Activo)",
			"Continu (Actif)",
			"Dauer (Aktiv)",
			"Непрер. (Раб.)",
			"Contínuo (Ativo)",
			"Continuo (Attivo)"
		} },
		// PreviewContinuousWarning
		{ {
			"Continuous (Warn)",
			"持续校准(告警)",
			"持續校準(告警)",
			"連続補正(警告)",
			"연속 보정(경고)",
			"Continuo (Aviso)",
			"Continu (Alerte)",
			"Dauer (Warn.)",
			"Непрер. (Тревога)",
			"Contínuo (Aviso)",
			"Continuo (Avviso)"
		} },

		// ContinuousViewTitle
		{ {
			"Continuous Calibration Monitor",
			"持续校准监控",
			"持續校準監控",
			"連続キャリブレーション監視",
			"연속 보정 모니터",
			"Monitor de calibración continua",
			"Moniteur de calibration continue",
			"Dauerkalibrierungs-Monitor",
			"Монитор непрерывной калибровки",
			"Monitor de calibração contínua",
			"Monitor calibrazione continua"
		} },
		// ContinuousViewSubtitle
		{ {
			"Live background drift refinement (mount target onto reference)",
			"后台实时漂移精修（请将目标设备固定在参考设备上）",
			"背景即時漂移精修（請將目標裝置固定在參考裝置上）",
			"バックグラウンド連続ドリフト補正（対象を基準側へ固定）",
			"백그라운드 실시간 드리프트 보정 (대상 장치를 기준 장치에 고정)",
			"Ajuste continuo de deriva en segundo plano (fije objetivo en ref.)",
			"Correction continue de la dérive (fixez la cible sur la référence)",
			"Laufende Driftkorrektur (Zielgerät am Referenzgerät befestigen)",
			"Фоновая коррекция дрейфа (закрепите цель на опорном устройстве)",
			"Refinamento contínuo de desvio (fixe o alvo na referência)",
			"Correzione continua della deriva (fissa il target sul riferimento)"
		} },
		// UptimeFmt
		{ {
			"Up %02d:%02d",
			"运行 %02d:%02d",
			"運行 %02d:%02d",
			"稼働 %02d:%02d",
			"가동 %02d:%02d",
			"Activo %02d:%02d",
			"Durée %02d:%02d",
			"Laufzeit %02d:%02d",
			"Работа %02d:%02d",
			"Ativo %02d:%02d",
			"Attivo %02d:%02d"
		} },
		// ContinuousWaitingStatus
		{ {
			"Continuous: Waiting for samples",
			"持续校准：等待采集",
			"持續校準：等待採集",
			"連続補正：サンプル待機中",
			"연속 보정: 샘플 대기 중",
			"Continuo: esperando muestras",
			"Continu : attente d'échantillons",
			"Dauerhaft: Warte auf Samples",
			"Непрерывно: ожидание выборок",
			"Contínuo: aguardando amostras",
			"Continuo: in attesa di campioni"
		} },
		// BindingBannerFmt
		{ {
			"Ref %s (%s)  <-  Target %s (%s)",
			"基准 %s (%s)  <-  目标 %s (%s)",
			"基準 %s (%s)  <-  目標 %s (%s)",
			"基準 %s (%s)  <-  対象 %s (%s)",
			"기준 %s (%s)  <-  대상 %s (%s)",
			"Ref %s (%s)  <-  Obj %s (%s)",
			"Réf %s (%s)  <-  Cible %s (%s)",
			"Ref %s (%s)  <-  Ziel %s (%s)",
			"Опора %s (%s)  <-  Цель %s (%s)",
			"Ref %s (%s)  <-  Alvo %s (%s)",
			"Rif %s (%s)  <-  Target %s (%s)"
		} },
		// SlidingWindowSamplesCaption
		{ {
			"Sliding Window Samples",
			"滑动窗口采样",
			"滑動視窗取樣",
			"スライディングウィンドウ",
			"슬라이딩 윈도우 샘플",
			"Ventana deslizante",
			"Fenêtre glissante",
			"Gleitendes Fenster",
			"Скользящее окно",
			"Janela deslizante",
			"Finestra mobile"
		} },
		// AutoSolveThresholdFmt
		{ {
			"Auto-solve at %d samples",
			"满 %d 采样自动求解",
			"滿 %d 取樣自動求解",
			"%d サンプルで自動計算",
			"%d 샘플 시 자동 계산",
			"Autoajuste a %d muestras",
			"Résolution auto à %d éch.",
			"Auto-Lösung ab %d Samples",
			"Расчёт от %d выборок",
			"Autoajuste em %d amostras",
			"Calcolo auto a %d campioni"
		} },
		// LastDeltaRotationCaption
		{ {
			"Last Delta Rotation",
			"最近增量旋转",
			"最近增量旋轉",
			"直近の回転増分",
			"최근 증분 회전",
			"Último Δ rotación",
			"Dernier Δ rotation",
			"Letzte Δ-Rotation",
			"Последняя Δ поворота",
			"Último Δ rotação",
			"Ultimo Δ rotazione"
		} },
		// LastDeltaTranslationCaption
		{ {
			"Last Delta Offset",
			"最近增量位移",
			"最近增量位移",
			"直近の位置増分",
			"최근 증분 이동",
			"Último Δ posición",
			"Dernier Δ position",
			"Letzter Δ-Versatz",
			"Последний Δ сдвига",
			"Último Δ posição",
			"Ultimo Δ posizione"
		} },
		// DeltaRotationRmsCaption
		{ {
			"Delta Rotation RMS",
			"增量旋转残差",
			"增量旋轉殘差",
			"増分回転残差",
			"증분 회전 오차",
			"RMS Δ rotación",
			"RMS Δ rotation",
			"Δ-Rotation-RMS",
			"СКО Δ поворота",
			"RMS Δ rotação",
			"RMS Δ rotazione"
		} },
		// DeltaPositionRmsCaption
		{ {
			"Delta Position RMS",
			"增量位置残差",
			"增量位置殘差",
			"増分位置残差",
			"증분 위치 오차",
			"RMS Δ posición",
			"RMS Δ position",
			"Δ-Position-RMS",
			"СКО Δ позиции",
			"RMS Δ posição",
			"RMS Δ posizione"
		} },
		// StatSmoothUpdates
		{ {
			"Updates",
			"平滑更新",
			"平滑更新",
			"更新回数",
			"업데이트",
			"Actualiz.",
			"Mises à jour",
			"Updates",
			"Обновл.",
			"Atualiz.",
			"Aggiorn."
		} },
		// StatSolveCount
		{ {
			"Solves",
			"求解次数",
			"求解次數",
			"計算回数",
			"계산 횟수",
			"Cálculos",
			"Résol.",
			"Lösungen",
			"Расчёты",
			"Cálculos",
			"Calcoli"
		} },
		// StatRejectedSpikes
		{ {
			"Rejected",
			"拒绝突变",
			"拒絕突變",
			"異常拒否",
			"이상 거부",
			"Rechazos",
			"Rejets",
			"Abgelehnt",
			"Отклон.",
			"Rejeit.",
			"Scarti"
		} },
		// StatAutoSaved
		{ {
			"Saved",
			"自动保存",
			"自動儲存",
			"自動保存",
			"자동 저장",
			"Guardados",
			"Sauveg.",
			"Gespeich.",
			"Сохран.",
			"Salvos",
			"Salvati"
		} },
		// ActiveTransformCaption
		{ {
			"Active Spatial Transform",
			"当前生效空间变换",
			"目前生效空間變換",
			"現在の空間変換",
			"현재 적용된 공간 변환",
			"Transformación espacial activa",
			"Transformation spatiale active",
			"Aktive Raumtransformation",
			"Активное преобразование",
			"Transformação espacial ativa",
			"Trasformazione spaziale attiva"
		} },
		// YawShort
		{ { "Yaw", "偏航角", "偏航角", "ヨー", "요", "Guiñada", "Lacet", "Gieren", "Рыскание", "Guinada", "Imbardata" } },
		// PitchShort
		{ { "Pitch", "俯仰角", "俯仰角", "ピッチ", "피치", "Cabeceo", "Tangage", "Nicken", "Тангаж", "Arfagem", "Beccheggio" } },
		// RollShort
		{ { "Roll", "翻滚角", "翻滾角", "ロール", "롤", "Alabeo", "Roulis", "Rollen", "Крен", "Rolagem", "Rollio" } },
		// ScaleShort
		{ { "Scale", "缩放", "縮放", "スケール", "배율", "Escala", "Échelle", "Skal.", "Масштаб", "Escala", "Scala" } },
		// RealtimeLogCaption
		{ {
			"Live Log",
			"实时运行日志",
			"即時運行日誌",
			"リアルタイムログ",
			"실시간 로그",
			"Registro en vivo",
			"Journal en direct",
			"Live-Protokoll",
			"Журнал в реальном времени",
			"Registro em tempo real",
			"Log in tempo reale"
		} },
		// RecentInliersFmt
		{ {
			"Inliers %d / %d",
			"最近内点 %d / %d",
			"最近內點 %d / %d",
			"直近インライア %d / %d",
			"최근 인라이어 %d / %d",
			"Inliers %d / %d",
			"Inliers %d / %d",
			"Inlier %d / %d",
			"Инлаеры %d / %d",
			"Inliers %d / %d",
			"Inlier %d / %d"
		} },
		// WaitingFirstSolve
		{ {
			"Waiting for first solve",
			"等待首次求解",
			"等待首次求解",
			"初回計算待機中",
			"첫 계산 대기 중",
			"Esperando primer cálculo",
			"Attente premier calcul",
			"Warte auf erste Lösung",
			"Ожидание первого расчёта",
			"Aguardando primeiro cálculo",
			"In attesa del primo calcolo"
		} },
		// BtnExitContinuous
		{ {
			"Exit Continuous Calibration",
			"退出持续校准",
			"退出持續校準",
			"連続キャリブレーションを終了",
			"연속 보정 종료",
			"Salir de calibración continua",
			"Quitter la calibration continue",
			"Dauerkalibrierung beenden",
			"Выйти из непрерывной калибровки",
			"Sair da calibração contínua",
			"Esci dalla calibrazione continua"
		} },

		// FailureNotEnoughSamples
		{ {
			"Not enough valid samples",
			"有效样本不足",
			"有效樣本不足",
			"有効サンプルが不足しています",
			"유효한 샘플이 부족합니다",
			"No hay suficientes muestras válidas",
			"Échantillons valides insuffisants",
			"Nicht genügend gültige Samples",
			"Недостаточно пригодных выборок",
			"Amostras válidas insuficientes",
			"Campioni validi insufficienti"
		} },
		// FailureNoValidPairs
		{ {
			"Insufficient rotation variation; rotate devices in multiple directions",
			"旋转变化不足，请在不同方向转动设备",
			"旋轉變化不足，請在不同方向轉動裝置",
			"回転変化が不足しています。多方向に動かしてください",
			"회전 변화가 부족합니다. 여러 방향으로 장치를 회전하세요",
			"Variación angular insuficiente; rote en varias direcciones",
			"Variation de rotation insuffisante ; tournez dans plusieurs axes",
			"Zu wenig Rotationsänderung; in mehrere Richtungen drehen",
			"Недостаточный разброс вращения; вращайте в разных направлениях",
			"Variação de rotação insuficiente; gire em várias direções",
			"Variazione di rotazione insufficiente; ruota in più direzioni"
		} },
		// FailureRotationSolveFailed
		{ {
			"Rotation solve failed; please recalibrate",
			"旋转求解失败，请重新校准",
			"旋轉求解失敗，請重新校準",
			"回転計算に失敗しました。再試行してください",
			"회전 계산에 실패했습니다. 다시 보정하세요",
			"Error al calcular la rotación; recalibre",
			"Échec du calcul de rotation ; recalibrez",
			"Rotationsberechnung fehlgeschlagen; neu kalibrieren",
			"Ошибка расчёта вращения; повторите калибровку",
			"Falha ao calcular rotação; recalibre",
			"Calcolo rotazione fallito; ricalibra"
		} },
		// FailureLowCoverage
		{ {
			"Insufficient rotation coverage; rotate slowly in multiple directions",
			"转动方向覆盖不足，请在不同方向缓慢转动",
			"轉動方向覆蓋不足，請在不同方向緩慢轉動",
			"回転方向のカバレッジ不足です。多方向にゆっくり回してください",
			"회전 방향 커버리지가 부족합니다. 여러 방향으로 천천히 회전하세요",
			"Cobertura angular insuficiente; gire despacio en varios ejes",
			"Couverture angulaire insuffisante ; tournez lentement sur plusieurs axes",
			"Rotationsabdeckung zu gering; langsam in alle Richtungen drehen",
			"Малый охват углов; медленно вращайте в разных плоскостях",
			"Cobertura angular insuficiente; gire devagar em várias direções",
			"Copertura angolare insufficiente; ruota piano in più direzioni"
		} },
		// FailureIllConditionedTranslation
		{ {
			"Translation ill-conditioned; add more rotation axes",
			"平移条件不足，请增加转动方向",
			"平移條件不足，請增加轉動方向",
			"並進計算の条件不足です。さらに多方向へ回転させてください",
			"이동 계산 조건이 부족합니다. 더 많은 방향으로 회전하세요",
			"Traslación mal condicionada; añada más ejes de rotación",
			"Translation mal conditionnée ; ajoutez d'autres axes",
			"Translation schlecht konditioniert; mehr Drehachsen nutzen",
			"Плохая обусловленность сдвига; добавьте оси вращения",
			"Translação mal condicionada; adicione mais eixos de rotação",
			"Traslazione mal condizionata; aggiungi altri assi di rotazione"
		} },
		// FailureTooManyOutliers
		{ {
			"Too many outliers; hold devices rigidly together and retry",
			"异常样本过多，请固定设备后重试",
			"異常樣本過多，請固定裝置後重試",
			"外れ値が多すぎます。デバイスをしっかり固定して再試行してください",
			"이상치가 너무 많습니다. 장치를 단단히 고정한 후 다시 시도하세요",
			"Demasiados valores atípicos; sujete firme y reintente",
			"Trop de valeurs aberrantes ; maintenez fermement et réessayez",
			"Zu viele Ausreißer; Geräte fest zusammenhalten und wiederholen",
			"Слишком много выбросов; жёстко удерживайте устройства вместе",
			"Muitos outliers; segure os dispositivos firmes e tente de novo",
			"Troppi outlier; tieni fermi i dispositivi insieme e riprova"
		} },
		// FailureNonFiniteResult
		{ {
			"Solver produced non-finite values; please retry",
			"求解出现无效数值，请重试",
			"求解出現無效數值，請重試",
			"計算で無効な数値が発生しました。再試行してください",
			"계산에서 유효하지 않은 값이 발생했습니다. 다시 시도하세요",
			"El cálculo produjo valores no finitos; reintente",
			"Valeurs non finies détectées ; veuillez réessayer",
			"Berechnung ergab ungültige Werte; bitte wiederholen",
			"Получены некорректные числовые значения; повторите",
			"O cálculo gerou valores inválidos; tente novamente",
			"Il solutore ha prodotto valori non validi; riprova"
		} },
		// FailureExcessiveResidual
		{ {
			"Residual error too large; hold devices tightly and move more slowly",
			"残差过大，请固定设备并放慢动作重试",
			"殘差過大，請固定裝置並放慢動作重試",
			"残差が大きすぎます。しっかり固定してゆっくり動かしてください",
			"잔차가 너무 큽니다. 장치를 고정하고 더 천천히 움직여 다시 시도하세요",
			"Error residual excesivo; sujete firme y muévase más lento",
			"Erreur résiduelle trop élevée ; tenez fermement et ralentissez",
			"Restfehler zu groß; Geräte fest halten und langsamer bewegen",
			"Слишком большая невязка; держите жёстче и двигайте медленнее",
			"Erro residual alto; segure firme e mova mais devagar",
			"Errore residuo eccessivo; tieni saldo e muovi più lentamente"
		} },

		// GuidanceTrackingLostBothTitle
		{ {
			"Both Reference & Target Lost Tracking",
			"参考与目标设备均丢失追踪",
			"參考與目標裝置均遺失追蹤",
			"基準・対象デバイスの両方がトラッキングロスト",
			"기준 및 대상 장치 모두 트래킹 끊김",
			"Referencia y objetivo perdieron rastreo",
			"Référence et cible ont perdu le suivi",
			"Referenz & Ziel haben Tracking verloren",
			"Оба устройства потеряли трекинг",
			"Referência e alvo perderam rastreamento",
			"Riferimento e target hanno perso il tracciamento"
		} },
		// GuidanceTrackingLostRefTitle
		{ {
			"Reference Device Lost Tracking",
			"参考设备丢失追踪",
			"參考裝置遺失追蹤",
			"基準デバイスがトラッキングロスト",
			"기준 장치 트래킹 끊김",
			"Dispositivo de referencia sin rastreo",
			"L'appareil de référence a perdu le suivi",
			"Referenzgerät hat Tracking verloren",
			"Опорное устройство потеряло трекинг",
			"Dispositivo de referência perdeu rastreamento",
			"Dispositivo di riferimento senza tracciamento"
		} },
		// GuidanceTrackingLostTargetTitle
		{ {
			"Target Device Lost Tracking",
			"目标设备丢失追踪",
			"目標裝置遺失追蹤",
			"対象デバイスがトラッキングロスト",
			"대상 장치 트래킹 끊김",
			"Dispositivo objetivo sin rastreo",
			"L'appareil cible a perdu le suivi",
			"Zielgerät hat Tracking verloren",
			"Целевое устройство потеряло трекинг",
			"Dispositivo-alvo perdeu rastreamento",
			"Dispositivo target senza tracciamento"
		} },
		// GuidanceTrackingLostDetail
		{ {
			"Keep devices inside tracking view and wait for recovery",
			"请确保设备处于追踪视野内，等待恢复",
			"請確保裝置處於追蹤視野內，等待恢復",
			"デバイスをトラッキング範囲内に保ち、復帰をお待ちください",
			"장치를 트래킹 영역 내에 두고 복구를 기다리세요",
			"Mantenga los dispositivos visibles y espere la recuperación",
			"Gardez les appareils dans la zone de suivi et patientez",
			"Geräte im Sichtfeld halten und auf Wiederherstellung warten",
			"Удерживайте устройства в зоне видимости трекинга",
			"Mantenha os dispositivos na área de rastreamento e aguarde",
			"Mantieni i dispositivi nell'area di tracciamento e attendi"
		} },
		// GuidancePreparingTitle
		{ {
			"Initializing Calibration",
			"正在初始化校准",
			"正在初始化校準",
			"キャリブレーションを初期化中",
			"보정 초기화 중",
			"Inicializando calibración",
			"Initialisation de la calibration",
			"Kalibrierung wird initialisiert",
			"Инициализация калибровки",
			"Inicializando calibração",
			"Inizializzazione calibrazione"
		} },
		// GuidancePreparingDetail
		{ {
			"Hold both devices firmly together",
			"请保持两台设备紧贴稳定",
			"請保持兩台裝置緊貼穩定",
			"2台のデバイスを密着させて安定させてください",
			"두 장치를 서로 단단히 밀착시켜 주세요",
			"Mantenga ambos dispositivos firmemente juntos",
			"Maintenez les deux appareils fermement ensemble",
			"Beide Geräte fest zusammenhalten",
			"Плотно прижмите оба устройства друг к другу",
			"Segure ambos os dispositivos firmemente juntos",
			"Tieni saldamente uniti entrambi i dispositivi"
		} },
		// GuidanceCheckingTrackingDetail
		{ {
			"Checking device tracking status...",
			"正在检查设备追踪状态...",
			"正在檢查裝置追蹤狀態...",
			"デバイスのトラッキング状態を確認中...",
			"장치 트래킹 상태 확인 중...",
			"Comprobando estado del rastreo...",
			"Vérification de l'état du suivi...",
			"Geräte-Trackingstatus wird geprüft...",
			"Проверка состояния трекинга устройств...",
			"Verificando status do rastreamento...",
			"Verifica stato tracciamento dispositivi..."
		} },
		// GuidanceTooFastTitle
		{ {
			"Moving Too Fast — Slow Down",
			"动作过快，请放慢速度",
			"動作過快，請放慢速度",
			"動きが速すぎます。ゆっくり動かしてください",
			"움직임이 너무 빠릅니다 — 속도를 줄이세요",
			"Movimiento muy rápido — reduzca el ritmo",
			"Mouvement trop rapide — ralentissez",
			"Zu schnell bewegt — langsamer werden",
			"Слишком быстрое движение — замедлитесь",
			"Movimento muito rápido — desacelere",
			"Movimento troppo rapido — rallenta"
		} },
		// GuidanceTooFastDetail
		{ {
			"Fast motion amplifies tracking latency error; rotate smoothly and slowly",
			"速度过快会放大追踪延迟误差，请平稳缓慢转动",
			"速度過快會放大追蹤延遲誤差，請平穩緩慢轉動",
			"速すぎると遅延誤差が増大します。滑らかにゆっくり回してください",
			"너무 빠르면 트래킹 지연 오차가 커집니다. 부드럽고 천천히 회전하세요",
			"Mover rápido amplifica el error de latencia; gire despacio y suave",
			"La vitesse amplifie l'erreur de latence ; tournez doucement",
			"Schnelle Bewegung verstärkt Latenzfehler; ruhig und langsam drehen",
			"Быстрые движения усиливают ошибку задержки; вращайте плавно",
			"Movimentos rápidos ampliam o erro de latência; gire devagar",
			"Movimenti rapidi amplificano l'errore di latenza; ruota piano"
		} },
		// GuidanceSingleAxisTitle
		{ {
			"Single-Plane Motion — Vary Rotation Axes",
			"转动方向较单一，请多方向转动",
			"轉動方向較單一，請多方向轉動",
			"回転方向が偏っています。多方向に動かしてください",
			"회전 방향이 단조롭습니다 — 다양한 축으로 회전하세요",
			"Movimiento plano — varíe los ejes de giro",
			"Mouvement sur un plan — variez les axes",
			"Bewegung zu einseitig — Drehachsen variieren",
			"Одноплоскостное движение — меняйте оси",
			"Movimento em plano único — varie os eixos",
			"Movimento su un piano — varia gli assi"
		} },
		// GuidanceSingleAxisDetail
		{ {
			"Avoid spinning in one plane; include tilting and rolling motions",
			"不要只在同一平面画圈，请加入倾斜与翻转动作",
			"不要只在同一平面畫圈，請加入傾斜與翻轉動作",
			"同一平面だけで回さず、傾けたりひねったりする動きを加えてください",
			"한 평면에서만 돌리지 말고 기울이기와 비틀기 동작을 포함하세요",
			"No gire en un solo plano; incluya inclinaciones y giros",
			"Évitez un seul plan ; ajoutez inclinaisons et roulis",
			"Nicht nur in einer Ebene drehen; Neigen und Kippen einbauen",
			"Не вращайте в одной плоскости; добавьте наклоны и перевороты",
			"Evite girar em um único plano; inclua inclinações e rolagens",
			"Non ruotare su un solo piano; includi inclinazioni e rollio"
		} },
		// GuidanceRetryingDetail
		{ {
			"Continuing sample collection and retrying; keep moving slowly in a figure-8",
			"正在继续采集并自动重试，请紧握设备缓慢画 8 字",
			"正在繼續採集並自動重試，請緊握裝置緩慢畫 8 字",
			"サンプル収集を継続して再試行中。ゆっくり8の字を続けてください",
			"샘플 수집을 계속하며 재시도 중입니다. 장치를 쥐고 천천히 8자를 그리세요",
			"Recopilando y reintentando; siga trazando un 8 despacio",
			"Collecte en cours et nouvelle tentative ; continuez le 8 lentement",
			"Weitere Abtastung und Neuversuch; weiter langsam eine Acht ziehen",
			"Продолжаем сбор и пробуем снова; плавно описывайте восьмёрку",
			"Coletando e tentando novamente; continue o 8 devagar",
			"Raccolta e nuovo tentativo in corso; continua l'8 lentamente"
		} },
		// GuidanceSmallMotionTitle
		{ {
			"Rotation Range Too Small — Rotate Wider",
			"转动幅度偏小，请加大转动角度",
			"轉動幅度偏小，請加大轉動角度",
			"回転幅が小さすぎます。より大きく回してください",
			"회전 폭이 작습니다 — 더 크게 회전하세요",
			"Rango de giro corto — amplíe el movimiento",
			"Amplitude trop faible — tournez plus largement",
			"Drehbereich zu klein — weiter drehen",
			"Малая амплитуда поворота — вращайте шире",
			"Amplitude pequena — gire de forma mais ampla",
			"Ampiezza di rotazione ridotta — ruota di più"
		} },
		// GuidanceSmallMotionDetail
		{ {
			"Widen your figure-8 arc to cover more orientations",
			"请扩大画 8 字幅度，覆盖更多姿态方向",
			"請擴大畫 8 字幅度，覆蓋更多姿態方向",
			"8の字を大きく動かし、より多くの姿勢方向をカバーしてください",
			"더 다양한 자세 방향을 포괄하도록 8자 움직임을 크게 하세요",
			"Amplíe el arco del 8 para cubrir más orientaciones",
			"Élargissez la boucle en 8 pour couvrir plus d'orientations",
			"Acht-Bewegung vergrößern, um mehr Winkel abzudecken",
			"Увеличьте размах восьмёрки для большего охвата углов",
			"Amplie o arco em 8 para cobrir mais orientações",
			"Allarga l'arco a 8 per coprire più orientamenti"
		} },
		// GuidanceTooSlowTitle
		{ {
			"Moving Too Slowly or Still — Draw Figure-8",
			"转动过慢或静止，请缓慢画 8 字",
			"轉動過慢或靜止，請緩慢畫 8 字",
			"動きが遅すぎるか停止しています。ゆっくり8の字を描いてください",
			"너무 느리거나 정지 상태입니다 — 천천히 8자를 그리세요",
			"Muy lento o quieto — trace un 8 despacio",
			"Trop lent ou immobile — tracez un 8",
			"Zu langsam oder still — Acht zeichnen",
			"Слишком медленно или неподвижно — рисуйте 8-ку",
			"Muito devagar ou parado — faça um 8",
			"Troppo lento o fermo — disegna un 8"
		} },
		// GuidanceTooSlowDetail
		{ {
			"Keep both devices pressed together and rotate continuously",
			"保持两台设备紧贴并持续转动，以采集有效姿态",
			"保持兩台裝置緊貼並持續轉動，以採集有效姿態",
			"2台を密着させたまま連続して回転させ、有効な姿勢を収集してください",
			"두 장치를 밀착한 상태로 계속 회전시켜 유효한 자세를 수집하세요",
			"Mantenga ambos dispositivos juntos y gire de forma continua",
			"Maintenez les appareils ensemble et tournez en continu",
			"Beide Geräte zusammenhalten und gleichmäßig weiterdrehen",
			"Удерживайте устройства вместе и непрерывно вращайте их",
			"Mantenha os dispositivos juntos e gire continuamente",
			"Tieni uniti i dispositivi e ruotali con continuità"
		} },
		// GuidanceGoodTitle
		{ {
			"Good Pace",
			"动作节奏良好",
			"動作節奏良好",
			"良好なペースです",
			"움직임 속도 양호",
			"Buen ritmo",
			"Bon rythme",
			"Gutes Tempo",
			"Хороший темп",
			"Bom ritmo",
			"Buon ritmo"
		} },
		// GuidanceGoodDetail
		{ {
			"Keep moving smoothly and steadily in a 3D figure-8",
			"请保持缓慢匀速、多方向画 8 字",
			"請保持緩慢均速、多方向畫 8 字",
			"ゆっくり一定速度で、多方向に8の字を描き続けてください",
			"천천히 일정한 속도로 여러 방향의 8자 그리기를 유지하세요",
			"Siga moviéndose suave y constante trazando un 8 en 3D",
			"Continuez régulièrement en traçant un 8 en 3D",
			"Weiter gleichmäßig in einer 3D-Acht bewegen",
			"Продолжайте плавно описывать 3D-восьмёрку",
			"Continue movendo suave e firme em um 8 em 3D",
			"Continua a muoverti fluido e costante in un 8 3D"
		} },
		// GuidanceCancelledTitle
		{ {
			"Calibration Cancelled",
			"校准已取消",
			"校準已取消",
			"キャリブレーションを中止しました",
			"보정이 취소됨",
			"Calibración cancelada",
			"Calibration annulée",
			"Kalibrierung abgebrochen",
			"Калибровка отменена",
			"Calibração cancelada",
			"Calibrazione annullata"
		} },
		// GuidanceCancelledDetail
		{ {
			"Previous calibration restored",
			"已恢复原有校准配置",
			"已恢復原有校準設定",
			"以前のキャリブレーション設定を復元しました",
			"이전 보정 설정이 복원되었습니다",
			"Calibración anterior restaurada",
			"Calibration précédente restaurée",
			"Vorherige Kalibrierung wiederhergestellt",
			"Предыдущая калибровка восстановлена",
			"Calibração anterior restaurada",
			"Calibrazione precedente ripristinata"
		} },
		// GuidanceDevicesNotReadyTitle
		{ {
			"Devices Not Ready — Aborted",
			"设备未就绪，校准已中止",
			"裝置未就緒，校準已中止",
			"デバイスの準備未完了のため中止",
			"장치 준비 안 됨 — 보정 중단",
			"Dispositivos no listos — cancelado",
			"Appareils non prêts — abandon",
			"Geräte nicht bereit — abgebrochen",
			"Устройства не готовы — прервано",
			"Dispositivos não prontos — cancelado",
			"Dispositivi non pronti — interrotto"
		} },
		// GuidanceDevicesNotReadyDetail
		{ {
			"Ensure both reference and target devices are powered on and tracking",
			"请确认参考设备与目标设备均已开机并处于正常追踪状态",
			"請確認參考裝置與目標裝置均已開機並處於正常追蹤狀態",
			"基準デバイスと対象デバイスの電源が入り、正常にトラッキングされているか確認してください",
			"기준 및 대상 장치가 모두 켜져 있고 정상적으로 트래킹 중인지 확인하세요",
			"Verifique que referencia y objetivo estén encendidos y rastreando",
			"Vérifiez que la référence et la cible sont allumées et suivies",
			"Referenz- und Zielgerät müssen eingeschaltet und getrackt sein",
			"Убедитесь, что опорное и целевое устройства включены и отслеживаются",
			"Verifique se referência e alvo estão ligados e rastreando",
			"Verifica che riferimento e target siano accesi e tracciati"
		} },
		// GuidanceTrackingLostTimeoutTitle
		{ {
			"Tracking Lost Too Long — Failed",
			"追踪长时间丢失，校准失败",
			"追蹤長時間遺失，校準失敗",
			"トラッキングロストが長時間続いたため失敗",
			"장시간 트래킹 끊김 — 보정 실패",
			"Pérdida de rastreo prolongada — error",
			"Perte de suivi prolongée — échec",
			"Tracking zu lange verloren — fehlgeschlagen",
			"Долгая потеря трекинга — сбой",
			"Perda prolongada de rastreamento — falha",
			"Perdita di tracciamento prolungata — errore"
		} },
		// GuidanceTrackingLostTimeoutDetail
		{ {
			"Check base stations, dongles, and line-of-sight before retrying",
			"请检查基站、接收器与设备遮挡情况后重新校准",
			"請檢查基地台、接收器與裝置遮擋情況後重新校準",
			"ベースステーション・レシーバー・遮蔽物を確認してから再試行してください",
			"베이스 스테이션, 동글 및 시야 가림 여부를 확인한 후 다시 시도하세요",
			"Revise estaciones base, receptores y obstáculos antes de reintentar",
			"Vérifiez stations de base, dongles et visibilité avant de réessayer",
			"Basisstationen, Dongles und Sichtlinie vor Wiederholung prüfen",
			"Проверьте базовые станции, донглы и видимость перед повтором",
			"Verifique estações base, receptores e visada antes de tentar novamente",
			"Controlla stazioni base, dongle e visibilità prima di riprovare"
		} },
		// GuidanceTimeoutTitle
		{ {
			"Timed Out: Insufficient Data or Coverage",
			"校准超时：数据或角度覆盖不足",
			"校準逾時：資料或角度覆蓋不足",
			"タイムアウト：データまたは角度カバレッジ不足",
			"시간 초과: 데이터 또는 각도 커버리지 부족",
			"Tiempo agotado: datos o cobertura insuficientes",
			"Délai expiré : données ou couverture insuffisantes",
			"Zeitüberschreitung: Daten oder Abdeckung unzureichend",
			"Тайм-аут: недостаточно данных или охвата углов",
			"Tempo esgotado: dados ou cobertura insuficientes",
			"Tempo scaduto: dati o copertura insufficienti"
		} },
		// GuidanceTimeoutDetail
		{ {
			"Insufficient valid samples or 3D rotation coverage; click Retry and move slowly",
			"当前有效数据或立体转动角度不足，请点击重新校准并缓慢画 8 字",
			"目前有效資料或立體轉動角度不足，請點擊重新校準並緩慢畫 8 字",
			"有効データまたは立体的な回転角度が不足しています。再試行してゆっくり8の字を描いてください",
			"유효 데이터나 입체 회전 각도가 부족합니다. 다시 보정을 눌러 천천히 8자를 그리세요",
			"Faltan muestras o cobertura 3D; pulse Reintentar y muévase despacio",
			"Échantillons ou couverture 3D insuffisants ; réessayez lentement",
			"Zu wenig Samples oder 3D-Abdeckung; Wiederholen und langsam drehen",
			"Мало выборок или 3D-охвата; нажмите Повторить и двигайте медленнее",
			"Amostras ou cobertura 3D insuficientes; clique em Tentar novamente",
			"Campioni o copertura 3D insufficienti; clicca Riprova e muovi piano"
		} },
		// GuidanceSucceededTitle
		{ {
			"Calibration Complete",
			"校准完成",
			"校準完成",
			"キャリブレーション完了",
			"보정 완료",
			"Calibración completada",
			"Calibration terminée",
			"Kalibrierung abgeschlossen",
			"Калибровка завершена",
			"Calibração concluída",
			"Calibrazione completata"
		} },
		// GuidanceSucceededDetail
		{ {
			"Profile applied and saved",
			"配置已生效并保存",
			"設定已生效並儲存",
			"プロファイルを適用して保存しました",
			"프로필이 적용 및 저장되었습니다",
			"Perfil aplicado y guardado",
			"Profil appliqué et enregistré",
			"Profil angewendet und gespeichert",
			"Профиль применён и сохранён",
			"Perfil aplicado e salvo",
			"Profilo applicato e salvato"
		} },

		// LogRefDeviceInfoFmt
		{ {
			"Reference device ID: %u, serial: %s\n",
			"参考设备 ID：%u，序列号：%s\n",
			"參考裝置 ID：%u，序號：%s\n",
			"基準デバイス ID：%u、シリアル：%s\n",
			"기준 장치 ID: %u, 시리얼: %s\n",
			"ID de referencia: %u, serie: %s\n",
			"ID de référence : %u, série : %s\n",
			"Referenzgerät-ID: %u, Serie: %s\n",
			"ID опорного устройства: %u, серийный: %s\n",
			"ID de referência: %u, série: %s\n",
			"ID riferimento: %u, seriale: %s\n"
		} },
		// LogTargetDeviceInfoFmt
		{ {
			"Target device ID: %u, serial: %s\n",
			"目标设备 ID：%u，序列号：%s\n",
			"目標裝置 ID：%u，序號：%s\n",
			"対象デバイス ID：%u、シリアル：%s\n",
			"대상 장치 ID: %u, 시리얼: %s\n",
			"ID de objetivo: %u, serie: %s\n",
			"ID cible : %u, série : %s\n",
			"Zielgerät-ID: %u, Serie: %s\n",
			"ID целевого устройства: %u, серийный: %s\n",
			"ID do alvo: %u, série: %s\n",
			"ID target: %u, seriale: %s\n"
		} },
		// LogMissingRefDevice
		{ {
			"Missing reference device\n",
			"缺少参考设备\n",
			"缺少參考裝置\n",
			"基準デバイスが見つかりません\n",
			"기준 장치가 없습니다\n",
			"Falta el dispositivo de referencia\n",
			"Appareil de référence manquant\n",
			"Referenzgerät fehlt\n",
			"Отсутствует опорное устройство\n",
			"Dispositivo de referência ausente\n",
			"Dispositivo di riferimento mancante\n"
		} },
		// LogRefNotTracking
		{ {
			"Reference device is not currently tracking\n",
			"参考设备未正在追踪\n",
			"參考裝置未正在追蹤\n",
			"基準デバイスがトラッキングしていません\n",
			"기준 장치가 현재 트래킹 중이 아닙니다\n",
			"El dispositivo de referencia no está rastreando\n",
			"L'appareil de référence n'est pas suivi\n",
			"Referenzgerät wird derzeit nicht getrackt\n",
			"Опорное устройство сейчас не отслеживается\n",
			"O dispositivo de referência não está rastreando\n",
			"Il dispositivo di riferimento non è tracciato\n"
		} },
		// LogMissingTargetDevice
		{ {
			"Missing target device\n",
			"缺少目标设备\n",
			"缺少目標裝置\n",
			"対象デバイスが見つかりません\n",
			"대상 장치가 없습니다\n",
			"Falta el dispositivo objetivo\n",
			"Appareil cible manquant\n",
			"Zielgerät fehlt\n",
			"Отсутствует целевое устройство\n",
			"Dispositivo-alvo ausente\n",
			"Dispositivo target mancante\n"
		} },
		// LogTargetNotTracking
		{ {
			"Target device is not currently tracking\n",
			"目标设备未正在追踪\n",
			"目標裝置未正在追蹤\n",
			"対象デバイスがトラッキングしていません\n",
			"대상 장치가 현재 트래킹 중이 아닙니다\n",
			"El dispositivo objetivo no está rastreando\n",
			"L'appareil cible n'est pas suivi\n",
			"Zielgerät wird derzeit nicht getrackt\n",
			"Целевое устройство сейчас не отслеживается\n",
			"O dispositivo-alvo não está rastreando\n",
			"Il dispositivo target non è tracciato\n"
		} },
		// LogCalibrationAborted
		{ {
			"Calibration aborted!\n",
			"校准中止！\n",
			"校準中止！\n",
			"キャリブレーションを中止しました！\n",
			"보정이 중단되었습니다!\n",
			"¡Calibración cancelada!\n",
			"Calibration interrompue !\n",
			"Kalibrierung abgebrochen!\n",
			"Калибровка прервана!\n",
			"Calibração interrompida!\n",
			"Calibrazione interrotta!\n"
		} },
		// LogStartTimeAligned
		{ {
			"Starting calibration... (Algorithm: Time-Aligned)\n",
			"开始校准...（算法：时间对齐，抗延迟）\n",
			"開始校準...（演算法：時間對齊，抗延遲）\n",
			"キャリブレーションを開始...（方式：時間同期・遅延補正）\n",
			"보정 시작 중... (알고리즘: 시간 정렬)\n",
			"Iniciando calibración... (Algoritmo: Alineación temporal)\n",
			"Démarrage calibration... (Algorithme : Alignement temporel)\n",
			"Kalibrierung startet... (Algorithmus: Zeitabgleich)\n",
			"Запуск калибровки... (Алгоритм: синхронизация времени)\n",
			"Iniciando calibração... (Algoritmo: Alinhamento temporal)\n",
			"Avvio calibrazione... (Algoritmo: Allineamento temporale)\n"
		} },
		// LogStartOriginal
		{ {
			"Starting calibration... (Algorithm: Original)\n",
			"开始校准...（算法：原始）\n",
			"開始校準...（演算法：原始）\n",
			"キャリブレーションを開始...（方式：標準）\n",
			"보정 시작 중... (알고리즘: 표준)\n",
			"Iniciando calibración... (Algoritmo: Estándar)\n",
			"Démarrage calibration... (Algorithme : Standard)\n",
			"Kalibrierung startet... (Algorithmus: Standard)\n",
			"Запуск калибровки... (Алгоритм: стандартный)\n",
			"Iniciando calibração... (Algoritmo: Padrão)\n",
			"Avvio calibrazione... (Algoritmo: Standard)\n"
		} },
		// LogMoveSlowlyTip
		{ {
			"Move slowly and steadily in a figure-8; moving too fast reduces accuracy.\n",
			"请缓慢匀速画 8 字，速度过快会降低校准精度。\n",
			"請緩慢均速畫 8 字，速度過快會降低校準精度。\n",
			"ゆっくり一定速度で8の字を描いてください。速すぎると精度が低下します。\n",
			"천천히 일정한 속도로 8자를 그리세요. 너무 빠르면 보정 정확도가 떨어집니다.\n",
			"Muévase despacio y constante en forma de 8; ir rápido reduce la precisión.\n",
			"Décrivez un 8 lentement et régulièrement ; aller trop vite nuit à la précision.\n",
			"Langsam und gleichmäßig in einer Acht bewegen; zu schnell mindert Genauigkeit.\n",
			"Двигайте плавно и медленно восьмёркой; спешка снижает точность.\n",
			"Mova devagar e firme em forma de 8; ir rápido reduz a precisão.\n",
			"Muovi piano e costante a forma di 8; andare veloce riduce la precisione.\n"
		} },
		// LogTrackingTemporarilyLost
		{ {
			"Tracking temporarily lost, waiting for recovery...\n",
			"追踪暂时丢失，等待恢复...\n",
			"追蹤暫時遺失，等待恢復...\n",
			"トラッキングが一時的に失われました。復帰を待機中...\n",
			"트래킹이 일시적으로 끊겼습니다. 복구 대기 중...\n",
			"Rastreo perdido temporalmente, esperando recuperación...\n",
			"Suivi temporairement perdu, attente de reprise...\n",
			"Tracking vorübergehend verloren, warte auf Wiederherstellung...\n",
			"Трекинг временно потерян, ожидание восстановления...\n",
			"Rastreamento perdido temporariamente, aguardando recuperação...\n",
			"Tracciamento perso temporaneamente, in attesa di ripristino...\n"
		} },
		// LogTrackingLostAborted
		{ {
			"Tracking lost for too long, calibration aborted!",
			"追踪长时间丢失，校准中止！",
			"追蹤長時間遺失，校準中止！",
			"トラッキングロストが長時間続いたため中止しました！",
			"장시간 트래킹이 끊겨 보정이 중단되었습니다!",
			"Rastreo perdido demasiado tiempo, ¡calibración cancelada!",
			"Suivi perdu trop longtemps, calibration annulée !",
			"Tracking zu lange verloren, Kalibrierung abgebrochen!",
			"Трекинг потерян слишком надолго, калибровка прервана!",
			"Rastreamento perdido por muito tempo, calibração cancelada!",
			"Tracciamento perso troppo a lungo, calibrazione interrotta!"
		} },
		// LogTimeoutInsufficientCoverage
		{ {
			"Calibration timed out: insufficient orientation coverage; restart and move slowly",
			"校准超时：姿态覆盖不足，请重新开始并缓慢转动设备",
			"校準逾時：姿態覆蓋不足，請重新開始並緩慢轉動裝置",
			"タイムアウト：姿勢カバレッジ不足。最初からやり直し、ゆっくり動かしてください",
			"보정 시간 초과: 자세 커버리지 부족. 다시 시작하여 천천히 움직이세요",
			"Tiempo agotado: cobertura angular insuficiente; reinicie y mueva despacio",
			"Délai expiré : couverture angulaire insuffisante ; recommencez lentement",
			"Zeitüberschreitung: unzureichende Winkelabdeckung; langsam neu starten",
			"Тайм-аут: недостаточный охват углов; перезапустите и двигайте медленнее",
			"Tempo esgotado: cobertura angular insuficiente; reinicie e mova devagar",
			"Tempo scaduto: copertura angolare insufficiente; riavvia e muovi piano"
		} },
		// LogCalibrationCompleteMetricsFmt
		{ {
			"Calibration complete: rotRMS=%.3f deg, posRMS=%.2f mm, inliers=%d/%d, rejected=%d\n",
			"校准完成：旋转残差=%.3f°，位置残差=%.2f mm，内点=%d/%d，剔除=%d\n",
			"校準完成：旋轉殘差=%.3f°，位置殘差=%.2f mm，內點=%d/%d，剔除=%d\n",
			"完了：回転残差=%.3f°、位置残差=%.2f mm、インライア=%d/%d、除外=%d\n",
			"보정 완료: 회전 오차=%.3f°, 위치 오차=%.2f mm, 인라이어=%d/%d, 제외=%d\n",
			"Calibración completa: rotRMS=%.3f°, posRMS=%.2f mm, inliers=%d/%d, desc=%d\n",
			"Calibration terminée : rotRMS=%.3f°, posRMS=%.2f mm, inliers=%d/%d, rejet=%d\n",
			"Kalibrierung fertig: rotRMS=%.3f°, posRMS=%.2f mm, Inlier=%d/%d, verw=%d\n",
			"Готово: СКО пов.=%.3f°, СКО поз.=%.2f мм, инл.=%d/%d, отбр.=%d\n",
			"Calibração concluída: rotRMS=%.3f°, posRMS=%.2f mm, inliers=%d/%d, rej=%d\n",
			"Calibrazione completata: rotRMS=%.3f°, posRMS=%.2f mm, inlier=%d/%d, scarti=%d\n"
		} },
		// LogTimeOffsetLagFmt
		{ {
			"Time alignment: estimated target lag %.1f ms, corrected\n",
			"时间对齐：估计目标延迟 %.1f ms，已校正\n",
			"時間對齊：估計目標延遲 %.1f ms，已校正\n",
			"時間同期：対象遅延 %.1f ms を推定・補正しました\n",
			"시간 정렬: 대상 지연 %.1f ms 추정 및 보정됨\n",
			"Alineación temporal: retardo estimado %.1f ms, corregido\n",
			"Alignement temporel : retard cible estimé %.1f ms, corrigé\n",
			"Zeitabgleich: geschätzte Zielverzögerung %.1f ms korrigiert\n",
			"Синхронизация: оценка задержки цели %.1f мс учтена\n",
			"Alinhamento temporal: atraso estimado %.1f ms, corrigido\n",
			"Allineamento temporale: ritardo stimato %.1f ms, corretto\n"
		} },
		// LogTimeOffsetLeadFmt
		{ {
			"Time alignment: estimated target lead %.1f ms (reference lagged), corrected\n",
			"时间对齐：估计目标超前 %.1f ms（参考滞后），已校正\n",
			"時間對齊：估計目標超前 %.1f ms（參考滯後），已校正\n",
			"時間同期：対象先行 %.1f ms（基準遅延）を推定・補正しました\n",
			"시간 정렬: 대상 선행 %.1f ms(기준 지연) 추정 및 보정됨\n",
			"Alineación temporal: adelanto estimado %.1f ms (ref. atrasada), corregido\n",
			"Alignement temporel : avance cible estimée %.1f ms (réf. en retard), corrigée\n",
			"Zeitabgleich: geschätzter Zielvorlauf %.1f ms (Ref. verzögert) korrigiert\n",
			"Синхронизация: опережение цели %.1f мс (опора отстаёт) учтено\n",
			"Alinhamento temporal: avanço estimado %.1f ms (ref. atrasada), corrigido\n",
			"Allineamento temporale: anticipo stimato %.1f ms (rif. in ritardo), corretto\n"
		} },
		// LogTimeOffsetFallback
		{ {
			"Time alignment: no significant time offset detected, used original solver\n",
			"时间对齐：未检测到显著时间偏置，已使用原始算法\n",
			"時間對齊：未偵測到顯著時間偏置，已使用原始演算法\n",
			"時間同期：有意な時間オフセットが検出されないため標準方式を使用しました\n",
			"시간 정렬: 유의한 시간 오프셋이 감지되지 않아 표준 알고리즘을 사용했습니다\n",
			"Alineación temporal: sin desfase significativo, se usó el cálculo estándar\n",
			"Alignement temporel : aucun décalage notable, solveur standard utilisé\n",
			"Zeitabgleich: kein signifikanter Zeitversatz, Standardlöser verwendet\n",
			"Синхронизация: значимый сдвиг не выявлен, применён стандартный решатель\n",
			"Alinhamento temporal: sem desvio significativo, usado cálculo padrão\n",
			"Allineamento temporale: nessun offset significativo, usato solutore standard\n"
		} },
		// LogCalibrationSaved
		{ {
			"Calibration finished and profile saved\n",
			"校准完成，配置已保存\n",
			"校準完成，設定已儲存\n",
			"キャリブレーションが完了し、プロファイルを保存しました\n",
			"보정이 완료되어 프로필이 저장되었습니다\n",
			"Calibración finalizada y perfil guardado\n",
			"Calibration terminée et profil enregistré\n",
			"Kalibrierung abgeschlossen und Profil gespeichert\n",
			"Калибровка завершена, профиль сохранён\n",
			"Calibração concluída e perfil salvo\n",
			"Calibrazione completata e profilo salvato\n"
		} },
		// LogRetryCollectingFmt
		{ {
			"%s, continuing collection...\n",
			"%s，继续采集...\n",
			"%s，繼續採集...\n",
			"%s、収集を継続中...\n",
			"%s, 수집 계속 중...\n",
			"%s, continuando recopilación...\n",
			"%s, poursuite de la collecte...\n",
			"%s, Sammlung wird fortgesetzt...\n",
			"%s, продолжаем сбор данных...\n",
			"%s, continuando a coleta...\n",
			"%s, raccolta in corso...\n"
		} },
		// LogCalibrationCancelled
		{ {
			"\nCalibration cancelled\n",
			"\n已取消校准\n",
			"\n已取消校準\n",
			"\nキャリブレーションを中止しました\n",
			"\n보정이 취소되었습니다\n",
			"\nCalibración cancelada\n",
			"\nCalibration annulée\n",
			"\nKalibrierung abgebrochen\n",
			"\nКалибровка отменена\n",
			"\nCalibração cancelada\n",
			"\nCalibrazione annullata\n"
		} },
		// LogCollectingSamples
		{ {
			"Collecting calibration samples...\n",
			"正在收集校准样本...\n",
			"正在收集校準樣本...\n",
			"キャリブレーションサンプルを収集中...\n",
			"보정 샘플 수집 중...\n",
			"Recopilando muestras de calibración...\n",
			"Collecte des échantillons de calibration...\n",
			"Kalibrierungssamples werden gesammelt...\n",
			"Сбор калибровочных выборок...\n",
			"Coletando amostras de calibração...\n",
			"Raccolta campioni di calibrazione...\n"
		} },

		// ContStatusPausedHmd
		{ {
			"Continuous paused: Reference HMD disconnected",
			"连续校准已暂停：参考头显未连接",
			"持續校準已暫停：參考頭顯未連接",
			"連続補正一時停止：基準HMDが未接続です",
			"연속 보정 일시 중지: 기준 HMD 연결 끊김",
			"Continuo en pausa: visor ref. desconectado",
			"Continu en pause : casque réf. déconnecté",
			"Dauerhaft pausiert: Ref.-HMD getrennt",
			"Пауза: опорный шлем отключён",
			"Contínuo em pausa: HMD ref. desconectado",
			"Continuo in pausa: HMD rif. disconnesso"
		} },
		// ContStatusPausedMissingSerial
		{ {
			"Continuous paused: Missing bound device serial",
			"连续校准已暂停：缺少绑定设备序列号",
			"持續校準已暫停：缺少綁定裝置序號",
			"連続補正一時停止：バインド対象シリアルがありません",
			"연속 보정 일시 중지: 바인딩된 장치 시리얼 누락",
			"Continuo en pausa: falta serie del dispositivo",
			"Continu en pause : numéro de série manquant",
			"Dauerhaft pausiert: Seriennummer fehlt",
			"Пауза: не задан серийный номер устройства",
			"Contínuo em pausa: série do dispositivo ausente",
			"Continuo in pausa: seriale dispositivo mancante"
		} },
		// ContStatusPausedDeviceNotFound
		{ {
			"Continuous paused: Bound device not found",
			"连续校准已暂停：未找到绑定的设备",
			"持續校準已暫停：未找到綁定的裝置",
			"連続補正一時停止：バインドされたデバイスが見つかりません",
			"연속 보정 일시 중지: 바인딩된 장치를 찾을 수 없음",
			"Continuo en pausa: dispositivo vinculado no hallado",
			"Continu en pause : appareil lié introuvable",
			"Dauerhaft pausiert: Gerät nicht gefunden",
			"Пауза: привязанное устройство не найдено",
			"Contínuo em pausa: dispositivo vinculado ausente",
			"Continuo in pausa: dispositivo associato non trovato"
		} },
		// ContStatusRunning
		{ {
			"Continuous: Running",
			"连续校准：运行中",
			"持續校準：運行中",
			"連続補正：稼働中",
			"연속 보정: 실행 중",
			"Continuo: en ejecución",
			"Continu : actif",
			"Dauerhaft: Aktiv",
			"Непрерывно: работает",
			"Contínuo: em execução",
			"Continuo: in esecuzione"
		} },
		// ContStatusWaiting
		{ {
			"Continuous: Waiting",
			"连续校准：等待运行",
			"持續校準：等待運行",
			"連続補正：待機中",
			"연속 보정: 대기 중",
			"Continuo: esperando",
			"Continu : en attente",
			"Dauerhaft: Wartend",
			"Непрерывно: ожидание",
			"Contínuo: aguardando",
			"Continuo: in attesa"
		} },
		// ContStatusUpdated
		{ {
			"Continuous: Smoothly updated",
			"连续校准：已平滑更新",
			"持續校準：已平滑更新",
			"連続補正：スムーズに更新しました",
			"연속 보정: 부드럽게 업데이트됨",
			"Continuo: actualizado suavemente",
			"Continu : mis à jour en douceur",
			"Dauerhaft: Sanft aktualisiert",
			"Непрерывно: плавно обновлено",
			"Contínuo: atualizado suavemente",
			"Continuo: aggiornato fluidamente"
		} },
		// ContStatusRejected
		{ {
			"Continuous: Spike detected, update rejected",
			"连续校准：检测到突变，已拒绝更新",
			"持續校準：偵測到突變，已拒絕更新",
			"連続補正：急変を検出したため更新を拒否しました",
			"연속 보정: 급격한 변화 감지로 업데이트 거부됨",
			"Continuo: salto detectado, actualización rechazada",
			"Continu : saut détecté, mise à jour rejetée",
			"Dauerhaft: Sprung erkannt, Update abgelehnt",
			"Непрерывно: обнаружен скачок, отказ",
			"Contínuo: pico detectado, atualização rejeitada",
			"Continuo: picco rilevato, aggiornamento rifiutato"
		} },
		// ContStatusInvalid
		{ {
			"Continuous: Low sample quality, keeping current transform",
			"连续校准：样本质量不足，已保持当前校准",
			"持續校準：樣本品質不足，已保持目前校準",
			"連続補正：サンプル品質不足のため現在の設定を維持します",
			"연속 보정: 샘플 품질 부족으로 현재 보정 유지",
			"Continuo: baja calidad, manteniendo calibración actual",
			"Continu : qualité faible, transformation conservée",
			"Dauerhaft: Geringe Qualität, aktueller Wert bleibt",
			"Непрерывно: низкое качество, сохранён текущий сдвиг",
			"Contínuo: baixa qualidade, mantendo calibração atual",
			"Continuo: qualità bassa, mantengo calibrazione attuale"
		} },
		// ContLogEntered
		{ {
			"Entered continuous calibration mode; waiting for devices...",
			"已进入持续校准模式，等待设备连接与采集...",
			"已進入持續校準模式，等待裝置連線與採集...",
			"連続キャリブレーションモードに入りました。デバイス接続を待機中...",
			"연속 보정 모드에 진입했습니다. 장치 연결 및 수집 대기 중...",
			"Modo de calibración continua iniciado; esperando dispositivos...",
			"Mode calibration continue activé ; attente des appareils...",
			"Dauerkalibrierungsmodus aktiv; warte auf Geräte...",
			"Запущен режим непрерывной калибровки; ожидание устройств...",
			"Modo de calibração contínua iniciado; aguardando dispositivos...",
			"Modalità calibrazione continua avviata; attesa dispositivi..."
		} },
		// ContLogStarted
		{ {
			"Continuous calibration started; collecting sliding-window samples",
			"持续校准已启动，开始采集滑动窗口样本",
			"持續校準已啟動，開始採集滑動視窗樣本",
			"連続キャリブレーションを開始し、スライディングウィンドウ収集を始めました",
			"연속 보정이 시작되어 슬라이딩 윈도우 샘플 수집을 시작합니다",
			"Calibración continua iniciada; capturando ventana deslizante",
			"Calibration continue lancée ; collecte sur fenêtre glissante",
			"Dauerkalibrierung gestartet; sammle Fenster-Samples",
			"Непрерывная калибровка запущена; сбор выборок окна",
			"Calibração contínua iniciada; coletando janela deslizante",
			"Calibrazione continua avviata; raccolta finestra mobile"
		} },
		// ContLogUpdatedFmt
		{ {
			"Smooth update: Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, inliers %d/%d)",
			"平滑更新：Δ旋转 %.3f°，Δ位移 %.2f mm（残差 %.3f° / %.2f mm，内点 %d/%d）",
			"平滑更新：Δ旋轉 %.3f°，Δ位移 %.2f mm（殘差 %.3f° / %.2f mm，內點 %d/%d）",
			"スムーズ更新：Δ回転 %.3f°、Δ位置 %.2f mm（残差 %.3f° / %.2f mm、インライア %d/%d）",
			"부드러운 업데이트: Δ회전 %.3f°, Δ이동 %.2f mm (오차 %.3f° / %.2f mm, 인라이어 %d/%d)",
			"Ajuste suave: Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, inliers %d/%d)",
			"MàJ douce : Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, inliers %d/%d)",
			"Sanftes Update: Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, Inlier %d/%d)",
			"Плавное обновление: Δпов %.3f°, Δпоз %.2f мм (СКО %.3f° / %.2f мм, инл. %d/%d)",
			"Ajuste suave: Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, inliers %d/%d)",
			"Agg. fluido: Δrot %.3f°, Δpos %.2f mm (RMS %.3f° / %.2f mm, inlier %d/%d)"
		} },
		// ContLogRejectedFmt
		{ {
			"Large jump detected (Δrot %.2f°, Δpos %.1f mm); update rejected",
			"检测到较大跳变（Δ旋转 %.2f°，Δ位移 %.1f mm），已拒绝本次更新",
			"偵測到較大跳變（Δ旋轉 %.2f°，Δ位移 %.1f mm），已拒絕本次更新",
			"大きな跳躍を検出（Δ回転 %.2f°、Δ位置 %.1f mm）。今回の更新を拒否しました",
			"큰 급변 감지(Δ회전 %.2f°, Δ이동 %.1f mm)로 이번 업데이트를 거부했습니다",
			"Salto grande detectado (Δrot %.2f°, Δpos %.1f mm); rechazado",
			"Saut important détecté (Δrot %.2f°, Δpos %.1f mm) ; rejeté",
			"Großer Sprung erkannt (Δrot %.2f°, Δpos %.1f mm); abgelehnt",
			"Обнаружен скачок (Δпов %.2f°, Δпоз %.1f мм); обновление отклонено",
			"Grande salto detectado (Δrot %.2f°, Δpos %.1f mm); rejeitado",
			"Salto elevato rilevato (Δrot %.2f°, Δpos %.1f mm); rifiutato"
		} },
		// ContLogInvalid
		{ {
			"Insufficient orientation coverage or quality in sliding window; keeping current calibration",
			"滑窗样本方向覆盖或质量不足，保持当前校准",
			"滑窗樣本方向覆蓋或品質不足，保持目前校準",
			"ウィンドウ内サンプルの方向カバレッジまたは品質が不足しているため現状を維持します",
			"슬라이딩 윈도우 샘플의 방향 커버리지 또는 품질이 부족하여 현재 보정을 유지합니다",
			"Cobertura o calidad insuficiente en ventana; se mantiene la calibración",
			"Couverture ou qualité insuffisante ; calibration actuelle conservée",
			"Unzureichende Abdeckung/Qualität im Fenster; aktuelle Werte bleiben",
			"Малый охват или качество в окне; сохранена текущая калибровка",
			"Cobertura ou qualidade insuficiente na janela; mantendo calibração",
			"Copertura o qualità insufficiente nella finestra; calibrazione mantenuta"
		} },
		// ContLogPersisted
		{ {
			"Auto-saved smoothly refined spatial profile",
			"已自动保存平滑修正后的空间配置",
			"已自動儲存平滑修正後的空間設定",
			"スムーズ補正後の空間プロファイルを自動保存しました",
			"부드럽게 보정된 공간 프로필을 자동 저장했습니다",
			"Perfil espacial refinado guardado automáticamente",
			"Profil spatial affiné enregistré automatiquement",
			"Verfeinertes Raumprofil automatisch gespeichert",
			"Уточнённый профиль пространства автоматически сохранён",
			"Perfil espacial refinado salvo automaticamente",
			"Profilo spaziale affinato salvato automaticamente"
		} },
		// ContLogPreviewTargetLost
		{ {
			"Target device is not in tracking view; pausing new sample collection",
			"目标设备当前未处于追踪视野，暂停新增采样",
			"目標裝置目前未處於追蹤視野，暫停新增取樣",
			"対象デバイスがトラッキング範囲外のため新規サンプリングを一時停止中",
			"대상 장치가 트래킹 시야를 벗어나 새 샘플 수집을 일시 중지합니다",
			"Objetivo fuera de vista de rastreo; pausando nuevo muestreo",
			"Cible hors du champ de suivi ; collecte de nouveaux échantillons en pause",
			"Zielgerät nicht im Tracking-Bereich; Abtastung pausiert",
			"Целевое устройство вне зоны трекинга; сбор приостановлен",
			"Alvo fora da visão de rastreamento; pausando coleta",
			"Target fuori dalla vista di tracciamento; raccolta in pausa"
		} },

		// ErrRuntimeTitle
		{ {
			"Runtime Error",
			"运行时错误",
			"執行階段錯誤",
			"ランタイムエラー",
			"런타임 오류",
			"Error de ejecución",
			"Erreur d'exécution",
			"Laufzeitfehler",
			"Ошибка выполнения",
			"Erro de execução",
			"Errore di runtime"
		} },
		// ErrGlfwInitFailed
		{ {
			"Failed to initialize GLFW",
			"GLFW 初始化失败",
			"GLFW 初始化失敗",
			"GLFW の初期化に失敗しました",
			"GLFW 초기화 실패",
			"Error al inicializar GLFW",
			"Échec de l'initialisation de GLFW",
			"GLFW-Initialisierung fehlgeschlagen",
			"Не удалось инициализировать GLFW",
			"Falha ao inicializar o GLFW",
			"Inizializzazione di GLFW non riuscita"
		} },
		// ErrWindowCreateFailed
		{ {
			"Failed to create window",
			"创建窗口失败",
			"建立視窗失敗",
			"ウィンドウの作成に失敗しました",
			"창 생성에 실패했습니다",
			"Error al crear la ventana",
			"Échec de la création de la fenêtre",
			"Fenster konnte nicht erstellt werden",
			"Не удалось создать окно",
			"Falha ao criar a janela",
			"Creazione della finestra non riuscita"
		} },
		// ErrFramebufferIncomplete
		{ {
			"OpenGL framebuffer incomplete",
			"OpenGL 帧缓冲不完整",
			"OpenGL 影格緩衝區不完整",
			"OpenGL フレームバッファが不完全です",
			"OpenGL 프레임버퍼가 불완전합니다",
			"Framebuffer de OpenGL incompleto",
			"Framebuffer OpenGL incomplet",
			"OpenGL-Framebuffer unvollständig",
			"Буфер кадра OpenGL не завершён",
			"Framebuffer OpenGL incompleto",
			"Framebuffer OpenGL incompleto"
		} },
		// ErrAnotherInstanceRunning
		{ {
			"Another instance of Space Calibrator Next is already running",
			"已有另一个 Space Calibrator Next 实例正在运行",
			"已有另一個 Space Calibrator Next 執行個體正在執行",
			"Space Calibrator Next の別インスタンスがすでに起動しています",
			"Space Calibrator Next의 다른 인스턴스가 이미 실행 중입니다",
			"Ya hay otra instancia de Space Calibrator Next en ejecución",
			"Une autre instance de Space Calibrator Next est déjà active",
			"Eine andere Instanz von Space Calibrator Next läuft bereits",
			"Другой экземпляр Space Calibrator Next уже запущен",
			"Outra instância do Space Calibrator Next já está em execução",
			"Un'altra istanza di Space Calibrator Next è già in esecuzione"
		} },
		// ErrCreateOverlayFailedFmt
		{ {
			"Failed to create VR overlay: %s",
			"创建 VR 面板失败：%s",
			"建立 VR 面板失敗：%s",
			"VRオーバーレイの作成に失敗しました：%s",
			"VR 오버레이 생성 실패: %s",
			"Error al crear superposición VR: %s",
			"Échec de création de l'overlay VR : %s",
			"VR-Overlay konnte nicht erstellt werden: %s",
			"Не удалось создать оверлей VR: %s",
			"Falha ao criar sobreposição VR: %s",
			"Creazione overlay VR non riuscita: %s"
		} },
		// ErrReadSteamVRSettingFmt
		{ {
			"Failed to read \"%s\" setting: %s",
			"无法读取 \"%s\" 设置：%s",
			"無法讀取 \"%s\" 設定：%s",
			"設定 \"%s\" を読み取れません：%s",
			"\"%s\" 설정을 읽을 수 없습니다: %s",
			"No se pudo leer el ajuste \"%s\": %s",
			"Impossible de lire le paramètre « %s » : %s",
			"Einstellung „%s“ konnte nicht gelesen werden: %s",
			"Не удалось прочитать параметр «%s»: %s",
			"Falha ao ler a configuração \"%s\": %s",
			"Impossibile leggere l'impostazione \"%s\": %s"
		} },
		// ErrWriteSteamVRSettingFmt
		{ {
			"Failed to write \"%s\" setting: %s",
			"无法设置 \"%s\" 设置：%s",
			"無法寫入 \"%s\" 設定：%s",
			"設定 \"%s\" を書き込めません：%s",
			"\"%s\" 설정을 쓸 수 없습니다: %s",
			"No se pudo guardar el ajuste \"%s\": %s",
			"Impossible d'écrire le paramètre « %s » : %s",
			"Einstellung „%s“ konnte nicht geschrieben werden: %s",
			"Не удалось записать параметр «%s»: %s",
			"Falha ao gravar a configuração \"%s\": %s",
			"Impossibile scrivere l'impostazione \"%s\": %s"
		} },
		// ErrOpenVRInitFmt
		{ {
			"OpenVR error: %s",
			"OpenVR 错误：%s",
			"OpenVR 錯誤：%s",
			"OpenVR エラー：%s",
			"OpenVR 오류: %s",
			"Error de OpenVR: %s",
			"Erreur OpenVR : %s",
			"OpenVR-Fehler: %s",
			"Ошибка OpenVR: %s",
			"Erro do OpenVR: %s",
			"Errore OpenVR: %s"
		} },
		// ErrOpenVRInterfaceOutdatedFmt
		{ {
			"OpenVR error: %s interface is out of date",
			"OpenVR 错误：%s 版本过旧",
			"OpenVR 錯誤：%s 版本過舊",
			"OpenVR エラー：%s のバージョンが古すぎます",
			"OpenVR 오류: %s 버전이 오래되었습니다",
			"Error de OpenVR: la interfaz %s está obsoleta",
			"Erreur OpenVR : l'interface %s est obsolète",
			"OpenVR-Fehler: Schnittstelle %s ist veraltet",
			"Ошибка OpenVR: интерфейс %s устарел",
			"Erro do OpenVR: interface %s desatualizada",
			"Errore OpenVR: interfaccia %s obsoleta"
		} },
		// ErrDriverUnavailable
		{ {
			"Space Calibrator Next driver unavailable. Make sure SteamVR is running and the Space Calibrator Next addon is enabled in SteamVR settings.",
			"Space Calibrator Next 驱动不可用。请确认 SteamVR 正在运行，且已在 SteamVR 设置中启用 Space Calibrator Next 插件。",
			"Space Calibrator Next 驅動程式無法使用。請確認 SteamVR 正在執行，且已在 SteamVR 設定中啟用 Space Calibrator Next 外掛程式。",
			"Space Calibrator Next ドライバーが利用できません。SteamVR が起動しており、設定で Space Calibrator Next アドオンが有効になっているか確認してください。",
			"Space Calibrator Next 드라이버를 사용할 수 없습니다. SteamVR이 실행 중인지, SteamVR 설정에서 Space Calibrator Next 애드온이 활성화되어 있는지 확인하세요.",
			"Controlador de Space Calibrator Next no disponible. Asegúrese de que SteamVR esté ejecutándose y el complemento habilitado en SteamVR.",
			"Pilote Space Calibrator Next indisponible. Vérifiez que SteamVR fonctionne et que l'extension est activée dans ses paramètres.",
			"Space Calibrator Next-Treiber nicht verfügbar. Stellen Sie sicher, dass SteamVR läuft und das Add-on aktiviert ist.",
			"Драйвер Space Calibrator Next недоступен. Убедитесь, что SteamVR запущен и дополнение включено в настройках SteamVR.",
			"Driver do Space Calibrator Next indisponível. Verifique se o SteamVR está ativo e o complemento habilitado nas configurações.",
			"Driver Space Calibrator Next non disponibile. Assicurati che SteamVR sia avviato e il componente aggiuntivo sia abilitato."
		} },
		// ErrSetPipeModeFmt
		{ {
			"Couldn't set pipe mode. Error: %s",
			"无法设置管道模式。错误：%s",
			"無法設定管線模式。錯誤：%s",
			"パイプモードを設定できませんでした。エラー：%s",
			"파이프 모드를 설정할 수 없습니다. 오류: %s",
			"No se pudo configurar el modo de tubería. Error: %s",
			"Impossible de configurer le mode du canal. Erreur : %s",
			"Pipe-Modus konnte nicht gesetzt werden. Fehler: %s",
			"Не удалось задать режим канала. Ошибка: %s",
			"Não foi possível definir o modo do pipe. Erro: %s",
			"Impossibile impostare la modalità pipe. Errore: %s"
		} },
		// ErrDriverVersionMismatchFmt
		{ {
			"Incorrect driver version installed; try reinstalling Space Calibrator Next. (Client: %d, Driver: %d)",
			"已安装的驱动版本不匹配，请尝试重新安装 Space Calibrator Next。（客户端：%d，驱动：%d）",
			"已安裝的驅動程式版本不符，請嘗試重新安裝 Space Calibrator Next。（用戶端：%d，驅動程式：%d）",
			"インストールされているドライバーのバージョンが一致しません。再インストールしてください。（クライアント：%d、ドライバー：%d）",
			"설치된 드라이버 버전이 일치하지 않습니다. Space Calibrator Next를 다시 설치해 보세요. (클라이언트: %d, 드라이버: %d)",
			"Versión de controlador incorrecta; reinstale Space Calibrator Next. (Cliente: %d, Controlador: %d)",
			"Version du pilote incorrecte ; réinstallez Space Calibrator Next. (Client : %d, Pilote : %d)",
			"Falsche Treiberversion installiert; bitte Space Calibrator Next neu installieren. (Client: %d, Treiber: %d)",
			"Неверная версия драйвера; переустановите Space Calibrator Next. (Клиент: %d, Драйвер: %d)",
			"Versão de driver incorreta; tente reinstalar o Space Calibrator Next. (Cliente: %d, Driver: %d)",
			"Versione driver non corretta; reinstalla Space Calibrator Next. (Client: %d, Driver: %d)"
		} },
		// ErrWriteIPCRequestFmt
		{ {
			"Error writing IPC request. Error: %s",
			"写入 IPC 请求失败。错误：%s",
			"寫入 IPC 請求失敗。錯誤：%s",
			"IPC リクエストの書き込みに失敗しました。エラー：%s",
			"IPC 요청 쓰기 실패. 오류: %s",
			"Error al escribir solicitud IPC. Error: %s",
			"Erreur d'écriture de requête IPC. Erreur : %s",
			"Fehler beim Schreiben der IPC-Anfrage. Fehler: %s",
			"Ошибка записи IPC-запроса. Ошибка: %s",
			"Erro ao gravar solicitação IPC. Erro: %s",
			"Errore di scrittura richiesta IPC. Errore: %s"
		} },
		// ErrReadIPCResponseFmt
		{ {
			"Error reading IPC response. Error: %s",
			"读取 IPC 响应失败。错误：%s",
			"讀取 IPC 回應失敗。錯誤：%s",
			"IPC レスポンスの読み取りに失敗しました。エラー：%s",
			"IPC 응답 읽기 실패. 오류: %s",
			"Error al leer respuesta IPC. Error: %s",
			"Erreur de lecture de réponse IPC. Erreur : %s",
			"Fehler beim Lesen der IPC-Antwort. Fehler: %s",
			"Ошибка чтения IPC-ответа. Ошибка: %s",
			"Erro ao ler resposta IPC. Erro: %s",
			"Errore di lettura risposta IPC. Errore: %s"
		} },
		// ErrInvalidIPCResponseSizeFmt
		{ {
			"Invalid IPC response size: %u",
			"无效的 IPC 响应长度：%u",
			"無效的 IPC 回應長度：%u",
			"無効な IPC レスポンスサイズ：%u",
			"잘못된 IPC 응답 크기: %u",
			"Tamaño de respuesta IPC no válido: %u",
			"Taille de réponse IPC invalide : %u",
			"Ungültige IPC-Antwortgröße: %u",
			"Недопустимый размер IPC-ответа: %u",
			"Tamanho de resposta IPC inválido: %u",
			"Dimensione risposta IPC non valida: %u"
		} },
	};

	const char *const kLanguageCodes[kLanguageCount] = {
		"en", "zh-CN", "zh-TW", "ja", "ko", "es", "fr", "de", "ru", "pt", "it"
	};

	const char *const kLanguageNativeNames[kLanguageCount] = {
		"English", "简体中文", "繁體中文", "日本語", "한국어",
		"Español", "Français", "Deutsch", "Русский", "Português", "Italiano"
	};

	std::string g_languagePreference = "auto";
	Language g_activeLanguage = Language::En;
	bool g_fontsDirty = false;
	bool g_detectedCached = false;
	Language g_detectedSystemLanguage = Language::En;

	std::string ToLowerNormalizedTag(const std::string &input)
	{
		std::string out;
		out.reserve(input.size());
		for (size_t i = 0; i < input.size(); ++i)
		{
			const unsigned char c = static_cast<unsigned char>(input[i]);
			if (c == '_')
				out.push_back('-');
			else if (!std::isspace(c))
				out.push_back(static_cast<char>(std::tolower(c)));
		}
		return out;
	}

	bool StartsWithToken(const std::string &value, const char *prefix)
	{
		const size_t len = std::char_traits<char>::length(prefix);
		if (value.size() < len)
			return false;
		if (value.compare(0, len, prefix) != 0)
			return false;
		return value.size() == len || value[len] == '-';
	}
}

const char *LanguageCode(Language lang)
{
	const size_t idx = static_cast<size_t>(lang);
	if (idx >= kLanguageCount)
		return kLanguageCodes[0];
	return kLanguageCodes[idx];
}

const char *LanguageNativeName(Language lang)
{
	const size_t idx = static_cast<size_t>(lang);
	if (idx >= kLanguageCount)
		return kLanguageNativeNames[0];
	return kLanguageNativeNames[idx];
}

std::string NormalizeLanguagePreference(const std::string &pref)
{
	const std::string norm = ToLowerNormalizedTag(pref);
	if (norm.empty() || norm == "auto" || norm == "system")
		return "auto";

	bool matched = false;
	const Language resolved = ResolveLanguageFromTag(norm, &matched);
	if (!matched)
		return "auto";
	return LanguageCode(resolved);
}

bool TryParseExplicitLanguage(const std::string &pref, Language &outLang)
{
	const std::string normalized = NormalizeLanguagePreference(pref);
	if (normalized == "auto")
		return false;
	for (size_t i = 0; i < kLanguageCount; ++i)
	{
		if (normalized == kLanguageCodes[i])
		{
			outLang = static_cast<Language>(i);
			return true;
		}
	}
	return false;
}

Language ResolveLanguageFromTag(const std::string &bcp47Tag, bool *outMatched)
{
	const std::string tag = ToLowerNormalizedTag(bcp47Tag);
	if (outMatched)
		*outMatched = true;

	if (StartsWithToken(tag, "zh"))
	{
		// 繁體中文优先匹配 Hant / TW / HK / MO / CHT
		if (tag.find("-hant") != std::string::npos ||
			tag.find("-tw") != std::string::npos ||
			tag.find("-hk") != std::string::npos ||
			tag.find("-mo") != std::string::npos ||
			tag.find("-cht") != std::string::npos)
		{
			return Language::ZhTw;
		}
		return Language::ZhCn;
	}

	if (StartsWithToken(tag, "ja"))
		return Language::Ja;
	if (StartsWithToken(tag, "ko"))
		return Language::Ko;
	if (StartsWithToken(tag, "es"))
		return Language::Es;
	if (StartsWithToken(tag, "fr"))
		return Language::Fr;
	if (StartsWithToken(tag, "de"))
		return Language::De;
	if (StartsWithToken(tag, "ru"))
		return Language::Ru;
	if (StartsWithToken(tag, "pt"))
		return Language::Pt;
	if (StartsWithToken(tag, "it"))
		return Language::It;
	if (StartsWithToken(tag, "en"))
		return Language::En;

	if (outMatched)
		*outMatched = false;
	return Language::En;
}

Language ResolveLanguageFromPreferredTags(const std::vector<std::string> &tags)
{
	for (size_t i = 0; i < tags.size(); ++i)
	{
		bool matched = false;
		const Language lang = ResolveLanguageFromTag(tags[i], &matched);
		if (matched)
			return lang;
	}
	return Language::En;
}

Language DetectSystemLanguage()
{
#ifdef _WIN32
	ULONG numLanguages = 0;
	ULONG bufferSize = 0;
	if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLanguages, nullptr, &bufferSize) && bufferSize > 0)
	{
		std::vector<wchar_t> wideBuf(bufferSize, L'\0');
		if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numLanguages, wideBuf.data(), &bufferSize))
		{
			std::vector<std::string> tags;
			const wchar_t *cursor = wideBuf.data();
			while (*cursor != L'\0')
			{
				const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, cursor, -1, nullptr, 0, nullptr, nullptr);
				if (utf8Len > 1)
				{
					std::string utf8(static_cast<size_t>(utf8Len - 1), '\0');
					WideCharToMultiByte(CP_UTF8, 0, cursor, -1, &utf8[0], utf8Len, nullptr, nullptr);
					tags.push_back(utf8);
				}
				while (*cursor != L'\0')
					++cursor;
				++cursor;
			}
			if (!tags.empty())
				return ResolveLanguageFromPreferredTags(tags);
		}
	}

	const LANGID langId = GetUserDefaultUILanguage();
	const WORD primary = PRIMARYLANGID(langId);
	const WORD sub = SUBLANGID(langId);
	if (primary == LANG_CHINESE)
	{
		if (sub == SUBLANG_CHINESE_TRADITIONAL ||
			sub == SUBLANG_CHINESE_HONGKONG ||
			sub == SUBLANG_CHINESE_MACAU)
		{
			return Language::ZhTw;
		}
		return Language::ZhCn;
	}
	if (primary == LANG_JAPANESE)
		return Language::Ja;
	if (primary == LANG_KOREAN)
		return Language::Ko;
	if (primary == LANG_SPANISH)
		return Language::Es;
	if (primary == LANG_FRENCH)
		return Language::Fr;
	if (primary == LANG_GERMAN)
		return Language::De;
	if (primary == LANG_RUSSIAN)
		return Language::Ru;
	if (primary == LANG_PORTUGUESE)
		return Language::Pt;
	if (primary == LANG_ITALIAN)
		return Language::It;
#endif
	return Language::En;
}

Language GetDetectedSystemLanguage()
{
	if (!g_detectedCached)
	{
		g_detectedSystemLanguage = DetectSystemLanguage();
		g_detectedCached = true;
	}
	return g_detectedSystemLanguage;
}

void SetLanguagePreference(const std::string &pref)
{
	const std::string normalized = NormalizeLanguagePreference(pref);
	g_languagePreference = normalized;

	Language nextActive = Language::En;
	if (!TryParseExplicitLanguage(normalized, nextActive))
		nextActive = GetDetectedSystemLanguage();

	if (nextActive != g_activeLanguage)
	{
		g_activeLanguage = nextActive;
		g_fontsDirty = true;
	}
}

const std::string &GetLanguagePreference()
{
	return g_languagePreference;
}

Language GetActiveLanguage()
{
	return g_activeLanguage;
}

bool ConsumeLocalizationFontsDirty()
{
	const bool dirty = g_fontsDirty;
	g_fontsDirty = false;
	return dirty;
}

const char *Tr(TextId id)
{
	return TrFor(g_activeLanguage, id);
}

const char *TrFor(Language lang, TextId id)
{
	const size_t idIdx = static_cast<size_t>(id);
	if (idIdx >= kTextIdCount)
		return "";

	size_t langIdx = static_cast<size_t>(lang);
	if (langIdx >= kLanguageCount)
		langIdx = 0;

	const char *text = kTranslations[idIdx].strings[langIdx];
	if (!text || text[0] == '\0')
		text = kTranslations[idIdx].strings[0];
	return text ? text : "";
}

std::string TrFormat(TextId id, ...)
{
	const char *fmt = Tr(id);
	if (!fmt || fmt[0] == '\0')
		return "";

	va_list args;
	va_start(args, id);
	va_list argsCopy;
	va_copy(argsCopy, args);
	const int needed = std::vsnprintf(nullptr, 0, fmt, args);
	va_end(args);

	if (needed < 0)
	{
		va_end(argsCopy);
		return fmt;
	}

	std::string out(static_cast<size_t>(needed) + 1, '\0');
	std::vsnprintf(&out[0], out.size(), fmt, argsCopy);
	va_end(argsCopy);
	out.resize(static_cast<size_t>(needed));
	return out;
}

std::string CollectGlyphTextForLanguage(Language lang)
{
	std::string out = "°·Δ—…•●<-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
	out += LanguageNativeName(lang);
	for (size_t i = 0; i < kTextIdCount; ++i)
	{
		const char *s = TrFor(lang, static_cast<TextId>(i));
		if (s && s[0] != '\0')
			out += s;
	}
	return out;
}

std::string CollectLanguageNativeNameGlyphs(Language lang)
{
	return LanguageNativeName(lang);
}
