// generated from Windows.winmd by one-v3/native/windows
if (op == "Windows.ApplicationModel.DataTransfer.DataPackageView.Contains")
  return sdkValue(env, sdkReceiver<winrt::Windows::ApplicationModel::DataTransfer::DataPackageView>(call).Contains(sdkString(call, 2)));
if (op == "Windows.ApplicationModel.DataTransfer.DataPackageView.GetTextAsync")
  return sdkPromise(env, sdkReceiver<winrt::Windows::ApplicationModel::DataTransfer::DataPackageView>(call).GetTextAsync());
if (op == "Windows.Storage.StorageFile.get_Name")
  return sdkValue(env, sdkReceiver<winrt::Windows::Storage::StorageFile>(call).Name());
if (op == "Windows.Storage.StorageFile.get_Path")
  return sdkValue(env, sdkReceiver<winrt::Windows::Storage::StorageFile>(call).Path());
if (op == "Windows.ApplicationModel.DataTransfer.Clipboard.GetContent")
  return sdkValue(env, winrt::Windows::ApplicationModel::DataTransfer::Clipboard::GetContent());
if (op == "Windows.ApplicationModel.DataTransfer.StandardDataFormats.get_Text")
  return sdkValue(env, winrt::Windows::ApplicationModel::DataTransfer::StandardDataFormats::Text());
if (op == "Windows.Storage.Pickers.FileOpenPicker.ctor") {
  winrt::Windows::Storage::Pickers::FileOpenPicker picker;
  check_hresult(picker.as<IInitializeWithWindow>()->Initialize(window));
  return sdkValue(env, picker);
}
if (op == "Windows.Storage.Pickers.FileOpenPicker.get_FileTypeFilter.Append") {
  sdkReceiver<winrt::Windows::Storage::Pickers::FileOpenPicker>(call).FileTypeFilter().Append(sdkString(call, 2));
  return result;
}
if (op == "Windows.Storage.Pickers.FileOpenPicker.PickSingleFileAsync")
  return sdkPromise(env, sdkReceiver<winrt::Windows::Storage::Pickers::FileOpenPicker>(call).PickSingleFileAsync());
