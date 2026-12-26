def can_build(env, platform):
    env.module_add_dependencies("webm", ["opus", "vorbis"])
    return True


def get_opts(platform):
    from SCons.Variables import BoolVariable

    return [
        BoolVariable("webm_vp8", "Decode VP8 video in WebM files (in addition to VP9)", True),
        # On the web, the browser writes the video.
        BoolVariable("webm_encoder", "Write WebM files with VP8 video", platform != "web"),
    ]


def configure(env):
    if env["webm_encoder"]:
        # In the main environment, because the tests and libvpx need it as well.
        env.Append(CPPDEFINES=["WEBM_ENCODER_ENABLED"])


def get_doc_classes():
    return [
        "VideoStreamWebm",
    ]


def get_doc_path():
    return "doc_classes"
