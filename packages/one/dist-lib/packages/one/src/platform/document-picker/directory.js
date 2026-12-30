import{oneError as e}from"../errors.js";function t(){return Promise.reject(e("E_DOCUMENT_PICKER_UNAVAILABLE","DocumentPicker.getDirectory needs a macOS build"))}export{t as getDirectory};
