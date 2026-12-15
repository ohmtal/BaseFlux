#include "AudioManager.h"
#include "Main.h"

#define BASEFLUX_USE_MA

#ifdef BASEFLUX_USE_MA
    #define STB_VORBIS_HEADER_ONLY
    #include "lib/stb/stb_vorbis.c"

    #define MA_NO_DEVICE_IO
    #define MINIAUDIO_IMPLEMENTATION
    #include "lib/miniaudio/miniaudio.h"

    #undef STB_VORBIS_HEADER_ONLY
    #include "lib/stb/stb_vorbis.c"

#endif


namespace BaseFlux {
    //--------------------------------------------------------------------------
    void freeBuffer(Uint8*& mem ) {
        if (!mem) return;
        #ifdef BASEFLUX_USE_MA
            ma_free(mem, nullptr);
        #else
            SDL_free(mem);
        #endif
    }

    bool loadWavData(const char* filepath, WavData& outData) {
        #ifdef BASEFLUX_USE_MA
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
        ma_uint64 frameCount = 0;
        void* pAudioData = nullptr;

        ma_result result = ma_decode_file(filepath, &config, &frameCount, &pAudioData);
        if (result != MA_SUCCESS) {
            SDL_SetError("miniaudio error: %s", ma_result_description(result));
            return false;
        }

        outData.buffer = static_cast<Uint8*>(pAudioData);
        outData.len = static_cast<Uint32>(frameCount * ma_get_bytes_per_frame(config.format, config.channels));
        outData.spec.format = SDL_AUDIO_F32;
        outData.spec.channels = static_cast<int>(config.channels);
        outData.spec.freq = static_cast<int>(config.sampleRate);

        return true;
        #else
        return SDL_LoadWAV(filepath, &outData.spec, &outData.buffer, &outData.len);
        #endif
    }



    //--------------------------------------------------------------------------


    bool AudioManager::init() {
        // if (!mMain) {
        //     SDL_Log("[error] Init failed! Main object not set.");
        //     return false;
        // }

        if (mAudioDevice != 0) {
             SDL_Log("[info] Skipping init - mAudioDevice is set (%d)?!", mAudioDevice);
            return true;
        }


        mAudioDevice = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);

        // if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &mOutputSpec, nullptr)) {
        //     Log("[info] Audio output Hardware: %d Hz, %d Channels, Format id: %d ", mOutputSpec.freq, mOutputSpec.channels, mOutputSpec.format);
        // }
        SDL_Log("[info] Init Audiomanager ID:%d.", mAudioDevice);

        mInitialized = mAudioDevice != 0;

        return mInitialized;
    }
    //--------------------------------------------------------------------------
    void AudioManager::shutDown() {
        if (mShutDown) return;
        mShutDown = true;

        for (auto& [key, val] : mWavMap) {
            if (val.stream) {
                SDL_SetAudioStreamPutCallback(val.stream, nullptr, nullptr);
                unBindStream(val.stream);
                SDL_DestroyAudioStream(val.stream);
                val.stream = nullptr;
            }
            if (val.buffer) {
                freeBuffer(val.buffer);
                val.buffer = nullptr;
            }
        }
        mWavMap.clear();

        if (mAudioDevice != 0) {
            SDL_CloseAudioDevice(mAudioDevice);
            mAudioDevice = 0;
        }
    }

    //--------------------------------------------------------------------------
    bool AudioManager::bindStream(SDL_AudioStream* stream)
    {
        if (!isInitialized() || !stream) return false;
        SDL_AudioDeviceID currentDevice = SDL_GetAudioStreamDevice(stream);

        if (currentDevice == mAudioDevice) {
            return true;
        }
        if (currentDevice != 0) {
            SDL_UnbindAudioStream(stream);
        }
        return SDL_BindAudioStream(mAudioDevice, stream);
    }
    //--------------------------------------------------------------------------
    bool AudioManager::unBindStream(SDL_AudioStream* stream)
    {
        if (!isInitialized() || !stream) return false;
        SDL_UnbindAudioStream( stream);
        return (SDL_GetAudioStreamDevice(stream) == 0);
    }
    //--------------------------------------------------------------------------
    bool AudioManager::setMasterVolume(float value){
        if (isInitialized()) {
            return SDL_SetAudioDeviceGain(mAudioDevice, value);
        }
        return false;
    }
    //--------------------------------------------------------------------------
    float AudioManager::getMasterVolume(){
        return mAudioDevice ? SDL_GetAudioDeviceGain(mAudioDevice) : 1.0f;
    }
    //--------------------------------------------------------------------------
    void SDLCALL MyAudioLoopCallback(void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount) {
        WavData* data = (WavData*)userdata;
        if (additional_amount > 0) {
            SDL_PutAudioStreamData(stream, data->buffer, data->len);
        }
    }
    //--------------------------------------------------------------------------
    bool AudioManager::play(WavData* data, float gain , bool loop ) {
        if (!isInitialized() || !data || !data->stream)  return false;
        SDL_ClearAudioStream(data->stream);
        SDL_SetAudioStreamGain(data->stream, gain);

        if (loop) {
            SDL_SetAudioStreamGetCallback(data->stream, MyAudioLoopCallback, data);
        } else {
            SDL_SetAudioStreamGetCallback(data->stream, nullptr, nullptr);
        }

        SDL_PutAudioStreamData(data->stream, data->buffer, data->len);
        SDL_ResumeAudioStreamDevice(data->stream);
        return true;
    }
    bool AudioManager::play(const std::string& fileName, float gain, bool loop) {
        if (!isInitialized()) return false;
        WavData* data = get(fileName);

        if (!play(data,gain,loop))  {
            SDL_Log("[error] Invalid filename: %s", fileName.c_str());
            return false;
        }
        return true;
    }

    //--------------------------------------------------------------------------
    bool  AudioManager::stop(WavData* data) {
        if (!isInitialized() || !data || !data->stream) return false;
        SDL_SetAudioStreamGetCallback(data->stream, nullptr, nullptr);
        SDL_ClearAudioStream(data->stream);
        return true;
    }
    bool AudioManager::stop(const std::string& fileName) {
        if (!isInitialized()) return false;
        WavData* data = get(fileName, false); // no autoload on stop!
        // if (!data || !data->stream) return false;
        return stop(data);
    }
    //--------------------------------------------------------------------------
    WavData* AudioManager::get(const std::string& fileName, bool noAutoLoad) {
        auto it = mWavMap.find(fileName);

        if (it != mWavMap.end()) {
            return &it->second;
        }

        if (noAutoLoad) return nullptr;

        // auto load
        // checked on add: if (isBlackListed(fileName)) return nullptr;
        if (!add(fileName)) return nullptr;

        // lookup again
        {
            auto it = mWavMap.find(fileName);

            if (it != mWavMap.end()) {
                return &it->second;
            }
        }

        return nullptr;
    }
    //--------------------------------------------------------------------------
    bool AudioManager::add(const std::string& fileName)
    {
        if (!isInitialized()) return false;
        if (!mMain) return false;
        if (isBlackListed(fileName)) {
            SDL_Log("[error] deny sound it's blacklisted: %s!", fileName.c_str());
            return false;
        }


        if (get(fileName, true) != nullptr) {
            SDL_Log("[error] deny sound double load: %s!", fileName.c_str());
            return false;
        }

        std::string lFileName = "";
        if (fileName.find(":/") == std::string::npos)
            lFileName = "sound:/" + fileName;
            else lFileName = fileName;

        mMain->setFullPath(lFileName);


        WavData wav_data;
        if (!loadWavData(lFileName.c_str(), wav_data)) {
            SDL_Log("[error]Couldn't load Wavefile:%s file: %s", fileName.c_str(), SDL_GetError());
            blacklist(fileName);
            return false;
        }


        wav_data.stream = SDL_CreateAudioStream(&wav_data.spec, nullptr);
        if (!wav_data.stream ) {
            SDL_Log("Couldn't create audio stream: %s", SDL_GetError());
            blacklist(fileName);
            return false;
        }

        if (!bindStream(wav_data.stream )) {
            SDL_Log("Failed to bind '%s' stream to device: %s", fileName.c_str(), SDL_GetError());
            SDL_DestroyAudioStream(wav_data.stream);
            freeBuffer(wav_data.buffer);
            blacklist(fileName);
            return false;
        }

        mWavMap[fileName] = wav_data;
        return true;
    }
    //--------------------------------------------------------------------------


}; //namespace
