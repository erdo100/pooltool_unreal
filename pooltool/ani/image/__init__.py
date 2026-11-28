from typing import TYPE_CHECKING

from pooltool.ani.image.io import (
    GzipArrayImages,
    HDF5Images,
    ImageStorageMethod,
    ImageZip,
    NpyImages,
)
from pooltool.ani.image.utils import ImageExt, gif, rgb2gray

if TYPE_CHECKING:
    from pooltool.ani.image.interface import (
        get_graphics_texture,
        image_array_from_texture,
        image_stack,
        save_images,
    )
else:
    # The renderers need Panda3D, so they are imported on first use. The image formats
    # (pooltool.ani.image.io) work without it.
    _INTERFACE_NAMES = (
        "get_graphics_texture",
        "image_array_from_texture",
        "image_stack",
        "save_images",
    )

    def __getattr__(name: str) -> object:
        if name not in _INTERFACE_NAMES:
            raise AttributeError(f"module {__name__!r} has no attribute {name!r}")
        from importlib import import_module

        value = getattr(import_module("pooltool.ani.image.interface"), name)
        globals()[name] = value
        return value

    def __dir__() -> list[str]:
        return sorted(set(globals()) | set(_INTERFACE_NAMES))


__all__ = [
    "GzipArrayImages",
    "HDF5Images",
    "ImageExt",
    "ImageStorageMethod",
    "ImageZip",
    "NpyImages",
    "get_graphics_texture",
    "gif",
    "image_array_from_texture",
    "image_stack",
    "rgb2gray",
    "save_images",
]
