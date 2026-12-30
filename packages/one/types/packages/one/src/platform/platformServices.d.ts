import { OneError } from "./errors.js";
import { openShare } from "./open/index.js";
export { useAudioPlayer, useAudioPlayerStatus, useAudioSampleListener, } from "./audio/hooks.js";
export { useBatteryLevel, useBatteryState, useLowPowerMode, usePowerState, } from "./battery/index.js";
export { AESEncryptionKey, AESSealedData } from "./crypto/index.js";
export { useKeepAwake } from "./keep-awake/index.js";
export { useCalendars, useLocales } from "./localization/index.js";
export { useNetworkState } from "./network/index.js";
export { usePreventScreenCapture } from "./screen-capture/index.js";
export { openShare } from "./open/index.js";
export declare const platformServices: {
    AppIcon: Readonly<{
        isSupported: () => Promise<boolean>;
        getCurrentName: () => Promise<string | undefined>;
        setIcon: (_name?: string) => Promise<void>;
        list: () => import("./app-icon/types.js").AppIconEntry[];
    }>;
    AppInfo: import("./app-info/types.js").ReloadableAppInfo;
    AppIntents: Readonly<{
        defineAction: (identifier: string, handler: import("./app-intents/contracts.js").AppIntentHandler) => () => void;
    }>;
    AppTracking: Readonly<{
        getPermissionStatus: () => import("./app-tracking/contracts.js").AppTrackingPermissionStatus;
        requestPermission: () => Promise<import("./app-tracking/contracts.js").AppTrackingPermissionStatus>;
    }>;
    Audio: Readonly<{
        PermissionError: typeof import("./errors.js").AudioPermissionError;
        BusyError: typeof import("./errors.js").AudioBusyError;
        getRecordingPermissionStatus: () => Promise<import("./audio/contracts.js").AudioRecordingPermission>;
        requestRecordingPermission: () => Promise<import("./audio/contracts.js").AudioRecordingPermission>;
        play: (uri: string, options?: import("./publicTypes.js").AudioPlayOptions) => Promise<import("./audio/contracts.js").AudioPlaybackStatus>;
        getPlaybackStatus: () => Promise<import("./audio/contracts.js").AudioPlaybackStatus>;
        pause: () => Promise<import("./audio/contracts.js").AudioPlaybackStatus>;
        resume: () => Promise<import("./audio/contracts.js").AudioPlaybackStatus>;
        seek: (positionMs: number) => Promise<import("./audio/contracts.js").AudioPlaybackStatus>;
        stop: () => Promise<void>;
        startRecording: () => Promise<import("./audio/contracts.js").AudioRecordingStatus>;
        startMicrophone: (options: import("./publicTypes.js").MicrophoneOptions) => Promise<import("./publicTypes.js").Microphone>;
        getRecordingStatus: () => Promise<import("./audio/contracts.js").AudioRecordingStatus>;
        pauseRecording: () => Promise<import("./audio/contracts.js").AudioRecordingStatus>;
        resumeRecording: () => Promise<import("./audio/contracts.js").AudioRecordingStatus>;
        stopRecording: () => Promise<import("./audio/contracts.js").AudioRecordingResult>;
        watchInterruptions: (onEvent: (event: import("./audio/contracts.js").AudioInterruptionEvent) => void) => (() => void);
        setNowPlayingInfo: (info: import("./audio/contracts.js").AudioNowPlayingInfo) => Promise<void>;
        clearNowPlayingInfo: () => Promise<void>;
        watchRemoteCommands: (onEvent: (event: import("./audio/contracts.js").AudioRemoteCommandEvent) => void) => (() => void);
        AudioPlayer: typeof import("./audio/player.js").AudioPlayer;
        createPlayer: typeof import("./audio/player.js").createPlayer;
    }>;
    Auth: Readonly<{
        Apple: import("./auth/types.js").AppleAuth;
    }>;
    BackgroundTasks: Readonly<{
        defineTask: (identifier: string, handler: import("./background-tasks/unavailable.js").BackgroundTaskHandler) => (() => void);
        submit: (identifier: string, options?: {
            earliestBeginDateMs?: number;
            requiresNetworkConnectivity?: boolean;
            requiresExternalPower?: boolean;
        }) => Promise<void>;
        getPending: () => Promise<import("./background-tasks/contracts.js").PendingBackgroundTask[]>;
        cancel: (identifier: string) => void;
    }>;
    Barometer: Readonly<{
        isAvailable: () => boolean;
        setUpdateInterval: (intervalMs: number) => void;
        addListener: (listener: (event: import("./barometer/types.js").BarometerMeasurement) => void) => import("./barometer/types.js").BarometerSubscription;
    }>;
    Battery: Readonly<{
        getLevel: () => Promise<number>;
        getState: () => Promise<import("./publicTypes.js").BatteryState>;
        getPowerState: () => Promise<import("./publicTypes.js").BatteryPowerState>;
        isLowPowerModeEnabled: () => Promise<boolean>;
        isAvailable: () => boolean;
        addLevelListener: (listener: (event: {
            batteryLevel: number;
        }) => void) => import("./publicTypes.js").BatterySubscription;
        addStateListener: (listener: (event: {
            batteryState: import("./publicTypes.js").BatteryState;
        }) => void) => import("./publicTypes.js").BatterySubscription;
        addLowPowerModeListener: (listener: (event: {
            lowPowerMode: boolean;
        }) => void) => import("./publicTypes.js").BatterySubscription;
    }>;
    Brightness: Readonly<{
        get: () => Promise<number>;
        set: (value: number) => Promise<void>;
        getSystem: () => Promise<number>;
        setSystem: (value: number) => Promise<void>;
        getSystemMode: () => Promise<import("./brightness/types.js").BrightnessMode>;
        setSystemMode: (mode: import("./brightness/types.js").BrightnessMode) => Promise<void>;
        isUsingSystem: () => Promise<boolean>;
        restoreSystem: () => Promise<void>;
        getPermissions: () => Promise<import("./brightness/types.js").BrightnessPermissionResponse>;
        requestPermissions: () => Promise<import("./brightness/types.js").BrightnessPermissionResponse>;
        isAvailable: () => boolean;
        addListener: (listener: (event: {
            brightness: number;
        }) => void) => import("./brightness/types.js").BrightnessSubscription;
    }>;
    Browser: Readonly<{
        BlockedError: typeof import("./errors.js").BrowserBlockedError;
        open: (url: string, options?: import("./browser/types.js").BrowserOpenOptions) => Promise<import("./browser/types.js").BrowserResult>;
        dismiss: () => Promise<import("./browser/types.js").BrowserResult>;
        openAuthSession: (url: string, redirectUrl?: string | null, options?: import("./browser/types.js").BrowserAuthSessionOptions) => Promise<import("./browser/types.js").BrowserAuthSessionResult>;
        dismissAuthSession: () => void;
        warmup: (_browserPackage?: string) => Promise<boolean>;
        mayLaunchUrl: (url: string, _browserPackage?: string) => Promise<boolean>;
    }>;
    Calendar: Readonly<{
        getPermissionStatus: () => import("./calendar/contracts.js").CalendarPermissionStatus;
        requestPermission: () => Promise<import("./calendar/contracts.js").CalendarPermissionStatus>;
        list: (_startMs: number, _endMs: number, _limit?: number) => Promise<import("./calendar/contracts.js").CalendarEvent[]>;
        create: (_input: import("./calendar/unavailable.js").CalendarEventInput) => Promise<string>;
        update: (_identifier: string, _originalStartMs: number, _changes: import("./calendar/contracts.js").CalendarEventChanges) => Promise<import("./calendar/contracts.js").CalendarEvent>;
        delete: (_identifier: string, _startMs: number) => Promise<void>;
        getRemindersPermissionStatus: () => import("./calendar/contracts.js").CalendarPermissionStatus;
        requestRemindersPermission: () => Promise<import("./calendar/contracts.js").CalendarPermissionStatus>;
        listReminders: (_limit?: number, _includeCompleted?: boolean) => Promise<import("./calendar/contracts.js").ReminderInfo[]>;
        createReminder: (_input: import("./calendar/contracts.js").ReminderInput) => Promise<string>;
        setReminderCompleted: (_identifier: string, _completed: boolean) => Promise<void>;
        deleteReminder: (_identifier: string) => Promise<void>;
    }>;
    Clipboard: Readonly<{
        getString: (options?: import("./clipboard/types.js").ClipboardGetStringOptions) => Promise<string>;
        setString: (text: string, options?: import("./clipboard/types.js").ClipboardSetStringOptions) => Promise<boolean>;
        hasString: () => Promise<boolean>;
        getImage: (options: import("./clipboard/types.js").ClipboardGetImageOptions) => Promise<import("./clipboard/types.js").ClipboardImage | null>;
        setImage: (base64Image: string) => Promise<void>;
        hasImage: () => Promise<boolean>;
        getUrl: () => Promise<string | null>;
        setUrl: (url: string) => Promise<void>;
        hasUrl: () => Promise<boolean>;
        addListener: (_listener: (event: import("./clipboard/types.js").ClipboardEvent) => void) => import("./clipboard/types.js").ClipboardSubscription;
    }>;
    Crypto: import("./crypto/types.js").Crypto;
    Device: Readonly<{
        getInfo: () => Promise<import("./device/contracts.js").DeviceInfo>;
        getLocalizationInfo: () => Promise<import("./device/contracts.js").LocalizationInfo>;
    }>;
    DeviceAttestation: Readonly<{
        getAvailability: () => import("./device-attestation/contracts.js").DeviceAttestationAvailability;
        generateKey: () => Promise<string>;
        attestKey: (_keyId: string, _clientDataHashBase64: string) => Promise<string>;
        generateAssertion: (_keyId: string, _clientDataHashBase64: string) => Promise<string>;
        generateDeviceToken: () => Promise<string>;
    }>;
    DocumentPicker: Readonly<{
        getDocument: (options?: import("./document-picker/types.js").DocumentPickerOptions) => Promise<import("./document-picker/types.js").DocumentPickerResult>;
        getDirectory: typeof import("./document-picker/directory.js").getDirectory;
    }>;
    Error: typeof OneError;
    FileSystem: Readonly<{
        NotFoundError: typeof import("./errors.js").FileNotFoundError;
        ExistsError: typeof import("./errors.js").FileExistsError;
        PermissionError: typeof import("./errors.js").FilePermissionError;
        getDirectories: () => import("./file-system/contracts.js").FileDirectories;
        getInfo: (uri: string) => Promise<import("./file-system/contracts.js").FileInfo>;
        readDirectory: (uri: string) => Promise<import("./file-system/contracts.js").FileEntry[]>;
        makeDirectory: (uri: string, intermediates?: boolean) => Promise<void>;
        writeFile: (uri: string, contents: string, encoding?: import("./file-system/contracts.js").FileEncoding) => Promise<void>;
        copy: (from: string, to: string) => Promise<void>;
        move: (from: string, to: string) => Promise<void>;
        delete: (uri: string) => Promise<void>;
        File: typeof import("./file-system/classes.js").File;
        Directory: typeof import("./file-system/classes.js").Directory;
        Paths: typeof import("./file-system/classes.js").Paths;
        FileHandle: typeof import("./file-system/classes.js").FileHandle;
        FileMode: Readonly<{
            readonly ReadWrite: 'rw';
            readonly ReadOnly: 'r';
            readonly WriteOnly: 'w';
            readonly Append: 'wa';
            readonly Truncate: 'wt';
        }>;
    }>;
    Haptics: import("./haptics/types.js").Haptics;
    ImageManipulator: Readonly<{
        transform: (uri: string, options?: import("./image-manipulator/index.js").ImageManipulatorOptions) => Promise<import("./image-manipulator/contracts.js").ImageTransformResult>;
    }>;
    ImagePicker: Readonly<{
        PermissionError: typeof import("./errors.js").ImagePickerPermissionError;
        launchLibrary: (options?: import("./image-picker/types.js").ImagePickerOptions) => Promise<import("./image-picker/types.js").ImagePickerResult>;
        launchCamera: (options?: import("./image-picker/types.js").ImagePickerOptions) => Promise<import("./image-picker/types.js").ImagePickerResult>;
        getCameraPermissions: () => Promise<import("./image-picker/types.js").ImagePickerPermissionResponse>;
        requestCameraPermissions: () => Promise<import("./image-picker/types.js").ImagePickerPermissionResponse>;
    }>;
    KeepAwake: Readonly<{
        isEnabled: () => Promise<boolean>;
        setEnabled: (enabled: boolean) => Promise<void>;
        activate: (tag?: string) => Promise<void>;
        deactivate: (tag?: string) => Promise<void>;
    }>;
    LanguageModel: Readonly<import("./publicTypes.js").LanguageModelApi>;
    LaunchScreen: import("./launchScreen/types.js").LaunchScreen;
    LightSensor: Readonly<{
        isAvailable: () => boolean;
        setUpdateInterval: (intervalMs: number) => void;
        addListener: (listener: (event: {
            illuminance: number;
            timestamp: number;
        }) => void) => import("./light-sensor/types.js").LightSensorSubscription;
    }>;
    LocalAuthentication: Readonly<{
        LockoutError: typeof import("./errors.js").LocalAuthenticationLockoutError;
        NotEnrolledError: typeof import("./errors.js").LocalAuthenticationNotEnrolledError;
        PasscodeNotSetError: typeof import("./errors.js").LocalAuthenticationPasscodeNotSetError;
        canEvaluatePolicy: () => import("./publicTypes.js").LocalAuthenticationStatus;
        evaluatePolicy: (_reason: string) => Promise<boolean>;
    }>;
    Localization: import("./localization/types.js").Localization;
    Location: Readonly<{
        PermissionError: typeof import("./errors.js").LocationPermissionError;
        UnavailableError: typeof import("./errors.js").LocationUnavailableError;
        getPermissionStatus: () => import("./location/contracts.js").LocationPermissionStatus;
        requestWhenInUsePermission: () => Promise<import("./location/contracts.js").LocationPermissionStatus>;
        getCurrentPosition: () => Promise<import("./location/contracts.js").LocationPosition>;
        watchPosition: (onPosition: (value: import("./location/contracts.js").LocationPosition) => void, onError: (error: OneError) => void, options?: {
            background?: boolean;
        }) => (() => void);
        geocodeAddress: (_address: string) => Promise<import("./location/contracts.js").LocationPlace[]>;
        reverseGeocode: (_latitude: number, _longitude: number) => Promise<import("./location/contracts.js").LocationPlace[]>;
        requestAlwaysAuthorization: () => Promise<import("./location/contracts.js").LocationPermissionStatus>;
        startMonitoring: (region: import("./location/contracts.js").LocationRegion) => Promise<void>;
        stopMonitoring: (identifier: string) => Promise<void>;
        monitoredRegions: () => import("./location/contracts.js").LocationRegion[];
        requestState: (identifier: string) => Promise<import("./location/contracts.js").RegionState>;
        addDidEnterRegionListener: (listener: (region: import("./location/contracts.js").LocationRegion) => void) => import("./location/index.js").RegionSubscription;
        addDidExitRegionListener: (listener: (region: import("./location/contracts.js").LocationRegion) => void) => import("./location/index.js").RegionSubscription;
    }>;
    MapServices: Readonly<{
        search: (_query: string, _center: import("./map-services/contracts.js").MapCoordinate, _radiusMeters?: number) => Promise<import("./map-services/contracts.js").MapPlace[]>;
        autocomplete: (_query: string, _center: import("./map-services/contracts.js").MapCoordinate, _radiusMeters?: number) => Promise<import("./map-services/contracts.js").MapSuggestion[]>;
        resolveSuggestion: (_id: string) => Promise<import("./map-services/contracts.js").MapPlace>;
        directions: (_origin: import("./map-services/contracts.js").MapCoordinate, _destination: import("./map-services/contracts.js").MapCoordinate, _transport?: import("./map-services/contracts.js").MapTransport) => Promise<import("./map-services/contracts.js").MapRoute>;
    }>;
    Motion: Readonly<{
        PermissionError: typeof import("./errors.js").MotionPermissionError;
        getAvailability: () => import("./motion/contracts.js").MotionAvailability;
        addListener: (sensor: import("./motion/contracts.js").MotionSensor, intervalMs: number, onReading: (reading: import("./motion/contracts.js").MotionReading) => void, onError: (error: OneError) => void) => (() => void);
    }>;
    Network: Readonly<{
        getState: () => Promise<import("./publicTypes.js").NetworkState>;
        addStateListener: (listener: (state: import("./publicTypes.js").NetworkState) => void) => import("./network/types.js").NetworkStateSubscription;
    }>;
    Notifications: Readonly<{
        PermissionError: typeof import("./errors.js").NotificationsPermissionError;
        getPermissions: () => Promise<import("./notifications/types.js").NotificationPermissionResponse>;
        requestPermissions: (_options?: import("./notifications/types.js").NotificationPermissionRequest) => Promise<import("./notifications/types.js").NotificationPermissionResponse>;
        getBadgeCount: () => Promise<number>;
        setBadgeCount: (_count: number) => Promise<boolean>;
        setCategory: (identifier: string, actions: import("./notifications/types.js").NotificationAction[], options?: import("./notifications/types.js").NotificationCategoryOptions) => Promise<import("./notifications/types.js").NotificationCategory>;
        getCategories: () => Promise<import("./notifications/types.js").NotificationCategory[]>;
        deleteCategory: (identifier: string) => Promise<boolean>;
        setChannel: (_channelId: string, channel: import("./notifications/types.js").NotificationChannelInput) => Promise<import("./notifications/types.js").NotificationChannel | null>;
        getChannel: (_channelId: string) => Promise<import("./notifications/types.js").NotificationChannel | null>;
        getChannels: () => Promise<import("./notifications/types.js").NotificationChannel[]>;
        deleteChannel: (_channelId: string) => Promise<void>;
        addReceivedListener: (_listener: (notification: import("./notifications/types.js").Notification) => void) => import("./notifications/types.js").NotificationSubscription;
        addResponseReceivedListener: (_listener: (response: import("./notifications/types.js").NotificationResponse) => void) => import("./notifications/types.js").NotificationSubscription;
        getDevicePushToken: () => Promise<import("./notifications/types.js").DevicePushToken>;
        isPushAvailable: () => boolean;
        addPushTokenListener: (_listener: (token: import("./notifications/types.js").DevicePushToken) => void) => import("./notifications/types.js").NotificationSubscription;
        setHandler: (_handler: import("./notifications/types.js").NotificationHandlerInput | null) => void;
        getLastResponse: () => import("./notifications/types.js").NotificationResponse | null;
        clearLastResponse: () => void;
        getPendingResponses: () => import("./notifications/types.js").NotificationResponse[];
        acknowledgeResponse: (_identifier: string) => void;
        schedule: (request: import("./notifications/types.js").NotificationScheduleInput) => Promise<string>;
        cancelScheduled: (_identifier: string) => Promise<void>;
        cancelAllScheduled: () => Promise<void>;
        getAllScheduled: () => Promise<import("./notifications/types.js").ScheduledNotification[]>;
        getPresented: () => Promise<import("./notifications/types.js").Notification[]>;
        dismiss: (identifier: string) => Promise<void>;
        dismissAll: () => Promise<void>;
        DEFAULT_ACTION_IDENTIFIER: "expo.modules.notifications.actions.DEFAULT";
    }>;
    Passkeys: import("./passkeys/types.js").PasskeysApi;
    Pedometer: Readonly<{
        isAvailable: () => boolean;
        watchStepCount: (listener: (result: {
            steps: number;
        }) => void) => import("./pedometer/types.js").PedometerSubscription;
        getStepCount: (start: Date, end: Date) => Promise<{
            steps: number;
        }>;
        getPermissions: () => Promise<import("./pedometer/types.js").PedometerPermissionResponse>;
        requestPermissions: () => Promise<import("./pedometer/types.js").PedometerPermissionResponse>;
    }>;
    PhotoLibrary: Readonly<{
        PermissionError: typeof import("./errors.js").PhotoLibraryPermissionError;
        NotFoundError: typeof import("./errors.js").PhotoLibraryNotFoundError;
        getAddPermissionStatus: () => import("./photo-library/contracts.js").PhotoLibraryPermissionStatus;
        requestAddPermission: () => Promise<import("./photo-library/contracts.js").PhotoLibraryPermissionStatus>;
        getReadPermissionStatus: () => import("./photo-library/contracts.js").PhotoLibraryPermissionStatus;
        requestReadPermission: () => Promise<import("./photo-library/contracts.js").PhotoLibraryPermissionStatus>;
        presentLimitedLibraryPicker: () => Promise<string[]>;
        listAssets: (_offset?: number, _limit?: number) => Promise<import("./photo-library/contracts.js").PhotoLibraryAssetPage>;
        getAsset: (_identifier: string) => Promise<import("./photo-library/contracts.js").PhotoLibraryAsset>;
        listAlbums: (_offset?: number, _limit?: number) => Promise<import("./photo-library/contracts.js").PhotoLibraryAlbumPage>;
        getAlbum: (_identifier: string) => Promise<import("./photo-library/contracts.js").PhotoLibraryAlbum>;
        createAlbum: (_title: string) => Promise<string>;
        renameAlbum: (_identifier: string, _title: string) => Promise<void>;
        listAlbumAssets: (_identifier: string, _offset?: number, _limit?: number) => Promise<import("./photo-library/contracts.js").PhotoLibraryAssetPage>;
        addAssetToAlbum: (_albumIdentifier: string, _assetIdentifier: string) => Promise<void>;
        removeAssetFromAlbum: (_albumIdentifier: string, _assetIdentifier: string) => Promise<void>;
        deleteAlbum: (_identifier: string) => Promise<void>;
        setFavorite: (_identifier: string, _favorite: boolean) => Promise<void>;
        deleteAsset: (_identifier: string) => Promise<void>;
        replaceImageContent: (_identifier: string, _uri: string) => Promise<void>;
        replaceVideoContent: (_identifier: string, _uri: string) => Promise<void>;
        revertAssetContent: (_identifier: string) => Promise<void>;
        exportOriginalAsset: (_identifier: string, _allowNetwork?: boolean) => Promise<string>;
        exportCurrentImage: (_identifier: string, _allowNetwork?: boolean) => Promise<string>;
        exportCurrentVideo: (_identifier: string, _allowNetwork?: boolean) => Promise<string>;
        saveImage: (_uri: string) => Promise<string>;
        saveVideo: (_uri: string) => Promise<string>;
    }>;
    Print: Readonly<{
        isAvailable: () => Promise<boolean>;
        printPdf: (fileUri: string, jobName?: string) => Promise<import("./print/contracts.js").PrintResult>;
    }>;
    Profiler: import("./publicTypes.js").OneProfilerApi;
    ProtectedStore: Readonly<{
        CancelledError: typeof import("./errors.js").ProtectedStoreCancelledError;
        AuthenticationError: typeof import("./errors.js").ProtectedStoreAuthenticationError;
        NotFoundError: typeof import("./errors.js").ProtectedStoreNotFoundError;
        ExistsError: typeof import("./errors.js").ProtectedStoreExistsError;
        createItem: (_key: string, _value: string, _policy: import("./protected-store/contracts.js").ProtectedStorePolicy) => Promise<void>;
        getItem: (_key: string, _reason: string, _policy: import("./protected-store/contracts.js").ProtectedStorePolicy) => Promise<string | null>;
        updateItem: (_key: string, _value: string, _reason: string, _policy: import("./protected-store/contracts.js").ProtectedStorePolicy) => Promise<void>;
        deleteItem: (_key: string, _reason: string, _policy: import("./protected-store/contracts.js").ProtectedStorePolicy) => Promise<void>;
    }>;
    Purchases: Readonly<{
        ConnectionError: typeof import("./errors.js").PurchaseConnectionError;
        getProducts: (_productIds: string[]) => Promise<import("./purchases/contracts.js").PurchaseProduct[]>;
        purchase: (_productId: string, _appAccountToken?: string) => Promise<import("./purchases/contracts.js").PurchaseResult>;
        getCurrentEntitlements: () => Promise<import("./purchases/contracts.js").PurchaseTransaction[]>;
        getUnfinishedTransactions: () => Promise<import("./purchases/contracts.js").PurchaseTransaction[]>;
        finishTransaction: (_transactionId: string, _options?: import("./purchases/contracts.js").PurchaseFinishOptions) => Promise<void>;
        addTransactionListener: (onUpdate: (update: import("./purchases/contracts.js").PurchaseUpdate) => void) => (() => void);
        sync: () => Promise<import("./purchases/contracts.js").PurchaseSyncResult>;
        showManageSubscriptions: () => Promise<void>;
    }>;
    QuickActions: Readonly<{
        setItems: (items: import("./quick-actions/contracts.js").QuickActionItem[]) => Promise<void>;
        getItems: () => Promise<import("./quick-actions/contracts.js").QuickActionItem[]>;
        getInitialAction: () => string | null;
        clearInitialAction: () => void;
        addListener: (listener: (id: string) => void) => () => void;
    }>;
    ScreenCapture: Readonly<{
        getState: () => Promise<import("./screen-capture/contracts.js").ScreenCaptureState>;
        captureWindow: () => Promise<import("./screen-capture/contracts.js").ScreenCaptureResult>;
        captureView: (viewTag: number) => Promise<import("./screen-capture/contracts.js").ScreenCaptureResult>;
        addStateListener: (onChange: (state: import("./screen-capture/contracts.js").ScreenCaptureState) => void) => (() => void);
        addScreenshotListener: (onScreenshot: (timestampMs: number) => void) => (() => void);
        prevent: (key?: string) => Promise<void>;
        allow: (key?: string) => Promise<void>;
        isPrevented: () => Promise<boolean>;
    }>;
    ScreenOrientation: Readonly<{
        getOrientation: () => Promise<import("./screen-orientation/contracts.js").ScreenOrientationValue>;
        lock: (value: import("./screen-orientation/contracts.js").ScreenOrientationLock) => Promise<import("./screen-orientation/contracts.js").ScreenOrientationValue>;
        unlock: () => Promise<import("./screen-orientation/contracts.js").ScreenOrientationValue>;
        addChangeListener: (onChange: (value: import("./screen-orientation/contracts.js").ScreenOrientationValue) => void) => (() => void);
    }>;
    SecureStore: Readonly<{
        getItem: (key: string, options?: import("./secure-store/types.js").SecureStoreOptions) => Promise<string | null>;
        setItem: (key: string, value: string, options?: import("./secure-store/types.js").SecureStoreOptions) => Promise<void>;
        deleteItem: (key: string, options?: import("./secure-store/types.js").SecureStoreOptions) => Promise<void>;
        getItemSync: (key: string, options?: import("./secure-store/types.js").SecureStoreOptions) => string | null;
        setItemSync: (key: string, value: string, options?: import("./secure-store/types.js").SecureStoreOptions) => void;
        deleteItemSync: (key: string, options?: import("./secure-store/types.js").SecureStoreOptions) => void;
    }>;
    Share: Readonly<{
        share: (items: import("./share/contracts.js").ShareItem[]) => Promise<import("./share/contracts.js").ShareResult>;
    }>;
    ShareTarget: Readonly<{
        getDrafts(_appGroup: string): Promise<import("./share-target/types.js").ShareTargetDraft[]>;
        discardDraft(_appGroup: string, _submissionId: string): Promise<void>;
    }>;
    Speech: Readonly<{
        isAvailable: () => boolean;
        getPermissions: () => Promise<import("./speech/types.js").SpeechPermissionResponse>;
        requestPermissions: () => Promise<import("./speech/types.js").SpeechPermissionResponse>;
        start: (options: import("./speech/types.js").SpeechStartOptions, onEvent: (event: import("./speech/types.js").SpeechEvent) => void) => import("./speech/types.js").SpeechSession;
    }>;
    SpeechSynthesis: Readonly<{
        readonly maxInputLength: number;
        speak: (text: string, options?: import("./speech-synthesis/types.js").SpeechSynthesisOptions) => void;
        stop: () => Promise<void>;
        pause: () => Promise<void>;
        resume: () => Promise<void>;
        isSpeaking: () => Promise<boolean>;
        getAvailableVoices: () => Promise<import("./speech-synthesis/types.js").SpeechSynthesisVoice[]>;
    }>;
    Storage: Readonly<{
        getItem: (key: string) => string | null;
        setItem: (key: string, value: string) => void;
        removeItem: (key: string) => void;
        getAllKeys: () => string[];
    }>;
    StoreReview: Readonly<{
        requestReview: () => Promise<void>;
    }>;
    Updates: import("./updates/types.js").UpdatesApi;
    openShare: typeof openShare;
};
