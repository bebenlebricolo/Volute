namespace VoluteProtoApp.Protocol;

public static class VoluteCommands
{
    public const string GetInfo = "GET_INFO";
    public const string SetMode = "SET_MODE";
    public const string GetStatus = "GET_STATUS";
    public const string IsPaginatedSession = "IS_PAGINATED_SESSION";
    public const string CancelPaginatedSession = "CANCEL_PAGINATED_SESSION";
    public const string GetTemp = "GET_TEMP";
    public const string GetTempUncal = "GET_TEMP_UNCAL";
    public const string SetTempCal = "SET_TEMP_CAL";
    public const string SetSensorRate = "SET_SENSOR_RATE";
    public const string GetSensorRate = "GET_SENSOR_RATE";
    public const string SetWindowSize = "SET_WINDOW_SIZE";
    public const string GetWindowSize = "GET_WINDOW_SIZE";
    public const string SetSmoothing = "SET_SMOOTHING";
    public const string GetSmoothing = "GET_SMOOTHING";
    public const string GetLogRate = "GET_LOG_RATE";
    public const string SetLogRate = "SET_LOG_RATE";
    public const string GetTempSample = "GET_TEMP_SAMPLE";
    public const string GetTempRange = "GET_TEMP_RANGE";
    public const string SetTime = "SET_TIME";
    public const string ClearMemory = "CLEAR_MEMORY";
}
