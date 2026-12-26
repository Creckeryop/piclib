//code is written by creckeryop (some things are taken from xerpi's vita2d thanks to him (https://github.com/xerpi))
#include "piclib.h"
#include <stdio.h>
#include <string.h>
#include <vitasdk.h>
#include <jpeglib.h>
#include <png.h>
#include <stdlib.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include "gif.h"

#define MAX_TEXTURE_SIZE 4096 //GXM Limit

#define PNG_SIGSIZE (8)

// How many pixels of a static WebP we may decode into a temporary buffer at once.
#define WEBP_TEMP_PIXEL_LIMIT (2 * 1024 * 1024)

static void read_png_fn(png_structp png_ptr, png_bytep data, png_size_t length)
{
	SceUID* fd = (SceUID *)png_get_io_ptr(png_ptr);
	sceIoRead(*fd, data, length);
}

vita2d_texture *load_PNG_file_part(const char *filename, int x, int y, int width, int height)
{
	if (x < 0 || y < 0 || width < 0 || height < 0)
	{
		return NULL;
	}
	png_byte pngsig[PNG_SIGSIZE];
	SceUID fd;

	if ((fd = sceIoOpen(filename, SCE_O_RDONLY, 0777)) < 0)
	{
		return NULL;
	}

	if (sceIoRead(fd, pngsig, PNG_SIGSIZE) != PNG_SIGSIZE)
	{
		sceIoClose(fd);
		return NULL;
	}

	if (png_sig_cmp(pngsig, 0, PNG_SIGSIZE) != 0)
	{
		sceIoClose(fd);
		return NULL;
	}

	png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (png_ptr == NULL)
	{
		sceIoClose(fd);
		return NULL;
	}

	png_infop info_ptr = png_create_info_struct(png_ptr);
	if (info_ptr == NULL)
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, (png_infopp)0, (png_infopp)0);
		return NULL;
	}

	if (setjmp(png_jmpbuf(png_ptr)))
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
		return NULL;
	}

	png_set_read_fn(png_ptr, (png_voidp)&fd, read_png_fn);
	png_set_sig_bytes(png_ptr, PNG_SIGSIZE);
	png_read_info(png_ptr, info_ptr);

	unsigned int width_info, height_info;
	int bit_depth, color_type;
	int interlace;

	png_get_IHDR(png_ptr, info_ptr, &width_info, &height_info, &bit_depth,
				 &color_type, &interlace, NULL, NULL);

	if (bit_depth == 16)
		png_set_strip_16(png_ptr);

	if (color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_palette_to_rgb(png_ptr);

	if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
		png_set_expand_gray_1_2_4_to_8(png_ptr);

	if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS))
		png_set_tRNS_to_alpha(png_ptr);

	if (color_type == PNG_COLOR_TYPE_RGB ||
		color_type == PNG_COLOR_TYPE_GRAY ||
		color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);

	if (color_type == PNG_COLOR_TYPE_GRAY ||
		color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
		png_set_gray_to_rgb(png_ptr);

	png_read_update_info(png_ptr, info_ptr);
	float scaleWidth = (float)width / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)height / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;

	if (scale <= 1.f)
	{
		scale = 1;
	}
	else if (scale <= 2.f)
	{
		scale = 2;
	}
	else if (scale <= 4.f)
	{
		scale = 4;
	}
	else if (scale <= 8.f)
	{
		scale = 8;
	}
	else
	{
		sceIoClose(fd);
		return NULL;
	}
	vita2d_texture *texture = vita2d_create_empty_texture(width / scale, height / scale);

	if (!texture)
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
		return NULL;
	}

	unsigned int *texture_data = vita2d_texture_get_datap(texture);

	unsigned int *trash = malloc(width_info << 2);
	int stride = vita2d_texture_get_stride(texture) >> 2;

	if (interlace == PNG_INTERLACE_ADAM7)
	{
		int s = scale;
		int output_height = height / s;
		int output_width = width / s;
		for (int pass = 0; pass < 7; ++pass)
		{
			int x_start = PNG_PASS_START_COL(pass);
			int y_start = PNG_PASS_START_ROW(pass);
			int x_step = 1 << PNG_PASS_COL_SHIFT(pass);
			int y_step = 1 << PNG_PASS_ROW_SHIFT(pass);
			int y_in = 0;

			for (int y_out = y_start; y_out < height_info; y_out += y_step)
			{
				png_read_row(png_ptr, (png_bytep)trash, NULL);
				if (y_out % s == 0 && y_out >= y && y_out - y < output_height)
				{
					int x_in = 0;
					for (int x_out = x_start; x_out < width_info; x_out += x_step, x_in++)
					{
						if (x_out % s == 0 && x_out / s >= x && x_out / s - x < output_width)
						{
							texture_data[(x_out / s - x) + (y_out / s - y) * stride] = trash[x_in];
						}
					}
				}
			}
		}
	}
	else
	{
		unsigned long skip = stride - width / scale;
		for (int i = 0; i < y; ++i)
		{
			png_read_row(png_ptr, (png_bytep)trash, NULL);
		}
		for (int i = 0; i < (int)(height / scale); ++i)
		{
			for (int k = 0; k < scale; ++k)
			{
				png_read_row(png_ptr, (png_bytep)trash, NULL);
			}
			unsigned int *row_ptr = trash + x;
			for (int j = 0; j < width / scale; ++j)
			{
				*texture_data++ = *row_ptr;
				row_ptr += (int)scale;
			}
			texture_data += skip;
		}
	}
	png_read_end(png_ptr, NULL);
	png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
	free(trash);
	sceIoClose(fd);

	return texture;
}

vita2d_texture *load_PNG_file_downscaled(const char *filename, int level)
{
	png_byte pngsig[PNG_SIGSIZE];
	SceUID fd;

	if ((fd = sceIoOpen(filename, SCE_O_RDONLY, 0777)) < 0)
	{
		return NULL;
	}

	if (sceIoRead(fd, pngsig, PNG_SIGSIZE) != PNG_SIGSIZE)
	{
		sceIoClose(fd);
		return NULL;
	}

	if (png_sig_cmp(pngsig, 0, PNG_SIGSIZE) != 0)
	{
		sceIoClose(fd);
		return NULL;
	}

	png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (png_ptr == NULL)
	{
		sceIoClose(fd);
		return NULL;
	}

	png_infop info_ptr = png_create_info_struct(png_ptr);
	if (info_ptr == NULL)
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, (png_infopp)0, (png_infopp)0);
		return NULL;
	}

	if (setjmp(png_jmpbuf(png_ptr)))
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
		return NULL;
	}

	png_set_read_fn(png_ptr, (png_voidp)&fd, read_png_fn);
	png_set_sig_bytes(png_ptr, PNG_SIGSIZE);
	png_read_info(png_ptr, info_ptr);

	unsigned int width_info, height_info;
	int bit_depth, color_type;
	int interlace;

	png_get_IHDR(png_ptr, info_ptr, &width_info, &height_info, &bit_depth,
				 &color_type, &interlace, NULL, NULL);

	if (bit_depth == 16)
		png_set_strip_16(png_ptr);

	if (color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_palette_to_rgb(png_ptr);

	if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
		png_set_expand_gray_1_2_4_to_8(png_ptr);

	if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS))
		png_set_tRNS_to_alpha(png_ptr);

	if (color_type == PNG_COLOR_TYPE_RGB ||
		color_type == PNG_COLOR_TYPE_GRAY ||
		color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);

	if (color_type == PNG_COLOR_TYPE_GRAY ||
		color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
		png_set_gray_to_rgb(png_ptr);

	png_read_update_info(png_ptr, info_ptr);
	float scaleWidth = (float)width_info / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)height_info / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
	scale = scale > level ? scale : level;

	if (scale <= 1.f)
	{
		scale = 1;
	}
	else if (scale <= 2.f)
	{
		scale = 2;
	}
	else if (scale <= 4.f)
	{
		scale = 4;
	}
	else if (scale <= 8.f)
	{
		scale = 8;
	}
	else
	{
		sceIoClose(fd);
		return NULL;
	}

	vita2d_texture *texture = vita2d_create_empty_texture(width_info / scale, height_info / scale);

	if (!texture)
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
		return NULL;
	}

	unsigned int *texture_data = vita2d_texture_get_datap(texture);
	unsigned int *trash = malloc(width_info << 2);
	int stride = vita2d_texture_get_stride(texture) >> 2;

	if (interlace == PNG_INTERLACE_ADAM7)
	{
		int s = scale;
		int output_height = height_info / s;
		int output_width = width_info / s;
		for (int pass = 0; pass < 7; ++pass)
		{
			int x_start = PNG_PASS_START_COL(pass);
			int y_start = PNG_PASS_START_ROW(pass);
			int x_step = 1 << PNG_PASS_COL_SHIFT(pass);
			int y_step = 1 << PNG_PASS_ROW_SHIFT(pass);
			int y_in = 0;

			for (int y_out = y_start; y_out < height_info; y_out += y_step)
			{
				png_read_row(png_ptr, (png_bytep)trash, NULL);
				if (y_out % s == 0 && y_out < output_height)
				{
					int x_in = 0;
					for (int x_out = x_start; x_out < width_info; x_out += x_step, x_in++)
					{
						if (x_out % s == 0 && x_out / s < output_width)
						{
							texture_data[x_out / s + y_out / s * stride] = trash[x_in];
						}
					}
				}
			}
		}
	}
	else
	{
		unsigned long skip = stride - width_info / scale;
		for (int i = 0; i < (int)(height_info / scale); ++i)
		{
			for (int k = 0; k < scale; ++k)
			{
				png_read_row(png_ptr, (png_bytep)trash, NULL);
			}
			unsigned int *row_ptr = trash;
			for (int j = 0; j < width_info / scale; ++j)
			{
				*texture_data++ = *row_ptr;
				row_ptr += (int)scale;
			}
			texture_data += skip;
		}
	}
	png_read_end(png_ptr, NULL);
	png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
	free(trash);
	sceIoClose(fd);

	return texture;
}

typedef struct
{
	struct jpeg_source_mgr pub;
	SceUID fd;
	JOCTET *buffer;
	boolean start_of_file;
} sce_io_src_mgr;

typedef sce_io_src_mgr *sce_io_src_ptr;

static void init_source(j_decompress_ptr cinfo)
{
	sce_io_src_ptr src = (sce_io_src_ptr)cinfo->src;
	src->start_of_file = TRUE;
}

static boolean fill_input_buffer(j_decompress_ptr cinfo)
{
	sce_io_src_ptr src = (sce_io_src_ptr)cinfo->src;

	size_t nbytes;
	src->start_of_file = FALSE;
	nbytes = (size_t)sceIoRead(src->fd, src->buffer, 4096);
	if (nbytes <= 0)
	{
		src->buffer[0] = (JOCTET)0xFF;
		src->buffer[1] = (JOCTET)JPEG_EOI;
		nbytes = 2;
	}
	src->pub.next_input_byte = src->buffer;
	src->pub.bytes_in_buffer = nbytes;
	return TRUE;
}

static void skip_input_data(j_decompress_ptr cinfo, long num_bytes)
{
	struct jpeg_source_mgr *src = cinfo->src;
	if (num_bytes > 0)
	{
		while (num_bytes > (long)src->bytes_in_buffer)
		{
			num_bytes -= (long)src->bytes_in_buffer;
			(void)(*src->fill_input_buffer)(cinfo);
		}
		src->next_input_byte += (size_t)num_bytes;
		src->bytes_in_buffer -= (size_t)num_bytes;
	}
}

static void term_source(j_decompress_ptr cinfo)
{
}

static void jpeg_vita_src(j_decompress_ptr cinfo, SceUID infile)
{
	sce_io_src_ptr src;
	if (cinfo->src == NULL)
	{
		cinfo->src = (struct jpeg_source_mgr *)(*cinfo->mem->alloc_small)((j_common_ptr)cinfo, JPOOL_PERMANENT,
																		  (size_t)sizeof(sce_io_src_mgr));
		src = (sce_io_src_ptr)cinfo->src;
		src->buffer = (JOCTET *)(*cinfo->mem->alloc_small)((j_common_ptr)cinfo, JPOOL_PERMANENT,
														   4096 * ((size_t)sizeof(JOCTET)));
	}

	src = (sce_io_src_ptr)cinfo->src;
	src->pub.init_source = init_source;
	src->pub.fill_input_buffer = fill_input_buffer;
	src->pub.skip_input_data = skip_input_data;
	src->pub.resync_to_restart = jpeg_resync_to_restart; /* use default method */
	src->pub.term_source = term_source;
	src->fd = infile;
	src->pub.bytes_in_buffer = 0;	 /* forces fill_input_buffer on first read */
	src->pub.next_input_byte = NULL; /* until buffer loaded */
}

vita2d_texture *load_JPEG_file_part(const char *filename, int x, int y, int width, int height)
{
	if (x < 0 || y < 0 || width < 0 || height < 0)
	{
		return NULL;
	}
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return NULL;
	}
	struct jpeg_decompress_struct jinfo;
	struct jpeg_error_mgr jerr;
	jinfo.err = jpeg_std_error(&jerr);

	jpeg_create_decompress(&jinfo);
	jpeg_vita_src(&jinfo, fd);
	jpeg_read_header(&jinfo, 1);
	if (x > jinfo.image_width || y > jinfo.image_height || x + width > jinfo.image_width || y + height > jinfo.image_height)
	{
		sceIoClose(fd);
		jpeg_destroy_decompress(&jinfo);
		return NULL;
	}

	float scaleWidth = (float)width / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)height / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;

	if (scale <= 1.f)
	{
		jinfo.scale_denom = 1;
	}
	else if (scale <= 2.f)
	{
		jinfo.scale_denom = 2;
	}
	else if (scale <= 4.f)
	{
		jinfo.scale_denom = 4;
	}
	else if (scale <= 8.f)
	{
		jinfo.scale_denom = 8;
	}
	else
	{
		sceIoClose(fd);
		jpeg_destroy_decompress(&jinfo);
		return NULL;
	}

	width /= jinfo.scale_denom;
	height /= jinfo.scale_denom;
	x /= jinfo.scale_denom;
	y /= jinfo.scale_denom;

	jpeg_start_decompress(&jinfo);

	vita2d_texture *texture = vita2d_create_empty_texture_format(width, height, jinfo.out_color_space == JCS_GRAYSCALE ? SCE_GXM_TEXTURE_FORMAT_U8_R111 : SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR);
	if (!texture)
	{
		jpeg_destroy_decompress(&jinfo);
		sceIoClose(fd);
		return NULL;
	}

	JSAMPROW row_pointer[1];
	*row_pointer = (unsigned char *)malloc(jinfo.output_width * jinfo.num_components);
	unsigned char *pointer = (unsigned char *)vita2d_texture_get_datap(texture);
	jpeg_skip_scanlines(&jinfo, y);
	unsigned int stride = width * jinfo.num_components;
	unsigned int skip = vita2d_texture_get_stride(texture) - stride;
	unsigned int x_start = x * jinfo.num_components;
	unsigned int x_end = x_start + stride;
	for (int l = 0; l < height; ++l)
	{
		jpeg_read_scanlines(&jinfo, row_pointer, 1);
		for (int i = x_start; i < x_end;)
			*pointer++ = (*row_pointer)[i++];
		pointer += skip;
	}
	jpeg_skip_scanlines(&jinfo, jinfo.output_height - y - height);
	jpeg_finish_decompress(&jinfo);
	jpeg_destroy_decompress(&jinfo);
	free(*row_pointer);
	sceIoClose(fd);
	return texture;
}

vita2d_texture *load_JPEG_file_downscaled(const char *filename, int level)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return NULL;
	}
	struct jpeg_decompress_struct jinfo;
	struct jpeg_error_mgr jerr;
	jinfo.err = jpeg_std_error(&jerr);

	jpeg_create_decompress(&jinfo);
	jpeg_vita_src(&jinfo, fd);
	jpeg_read_header(&jinfo, 1);

	float scaleWidth = (float)jinfo.image_width / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)jinfo.image_height / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
	scale = scale > level ? scale : level;

	if (scale <= 1.f)
	{
		jinfo.scale_denom = 1;
	}
	else if (scale <= 2.f)
	{
		jinfo.scale_denom = 2;
	}
	else if (scale <= 4.f)
	{
		jinfo.scale_denom = 4;
	}
	else if (scale <= 8.f)
	{
		jinfo.scale_denom = 8;
	}
	else
	{
		sceIoClose(fd);
		jpeg_destroy_decompress(&jinfo);
		return NULL;
	}

	jpeg_start_decompress(&jinfo);

	vita2d_texture *texture = vita2d_create_empty_texture_format(jinfo.output_width, jinfo.output_height, jinfo.out_color_space == JCS_GRAYSCALE ? SCE_GXM_TEXTURE_FORMAT_U8_R111 : SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR);
	if (!texture)
	{
		jpeg_destroy_decompress(&jinfo);
		sceIoClose(fd);
		return NULL;
	}

	JSAMPROW row_pointer[1];
	*row_pointer = (unsigned char *)malloc(jinfo.output_width * jinfo.num_components);
	unsigned char *pointer = (unsigned char *)vita2d_texture_get_datap(texture);
	unsigned int stride = jinfo.output_width * jinfo.num_components;
	unsigned int skip = vita2d_texture_get_stride(texture) - stride;
	for (int l = 0; l < jinfo.output_height; ++l)
	{
		jpeg_read_scanlines(&jinfo, row_pointer, 1);
		for (int i = 0; i < stride;)
			*pointer++ = (*row_pointer)[i++];
		pointer += skip;
	}
	jpeg_finish_decompress(&jinfo);
	jpeg_destroy_decompress(&jinfo);
	free(*row_pointer);
	sceIoClose(fd);
	return texture;
}

vita2d_texture *load_BMP_file_part(const char *filename, int x, int y, int width, int height)
{
	if (x < 0 || y < 0 || width < 0 || height < 0)
	{
		return NULL;
	}
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return NULL;
	}
	short magic = 0;
	sceIoRead(fd, (void *)&magic, 2);
	if (magic != 0x4D42)
	{
		sceIoClose(fd);
		return NULL;
	}
	unsigned int fSize, offset, dib_size, info_width, info_height;
	short bits;
	sceIoRead(fd, (void *)&fSize, 4);
	sceIoLseek(fd, 4, SEEK_CUR);
	sceIoRead(fd, (void *)&offset, 4);
	sceIoRead(fd, (void *)&dib_size, 4);
	sceIoRead(fd, (void *)&info_width, 4);
	sceIoRead(fd, (void *)&info_height, 4);
	if (x > info_width || y > info_height || x + width > info_width || y + height > info_height)
	{
		sceIoClose(fd);
		return NULL;
	}
	sceIoLseek(fd, 2, SEEK_CUR);
	sceIoRead(fd, (void *)&bits, 2);
	if (bits < 16 && bits > 32)
	{
		sceIoClose(fd);
		return NULL;
	}
	sceIoLseek(fd, dib_size - 16, SEEK_CUR);
	float scaleWidth = (float)width / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)height / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
	int shift;
	if (scale <= 1.f)
	{
		shift = 0;
	}
	else if (scale <= 2.f)
	{
		shift = 1;
	}
	else if (scale <= 4.f)
	{
		shift = 2;
	}
	else if (scale <= 8.f)
	{
		shift = 3;
	}
	else
	{
		return NULL;
	}
	width >>= shift;
	height >>= shift;
	x >>= shift;
	y >>= shift;
	vita2d_texture *texture = vita2d_create_empty_texture(width, height);

	if (!texture)
	{
		sceIoClose(fd);
		return NULL;
	}
	short bytes = bits >> 3;
	unsigned int row_stride = (bytes * info_width + 3) & ~3;
	unsigned char *row = malloc(row_stride), *row_ptr;
	unsigned int stride = vita2d_texture_get_stride(texture) >> 2;
	unsigned int *texture_data = (unsigned int *)vita2d_texture_get_datap(texture) + stride * (height - 1);
	unsigned int x_start = x * bytes << shift;
	unsigned int skip_rows = row_stride * ((1 << shift) - 1);
	sceIoLseek(fd, (info_height - ((height + y) << shift)) * row_stride, SEEK_CUR);
	for (int i = 0; i < height; ++i)
	{
		sceIoLseek(fd, skip_rows, SEEK_CUR);
		sceIoRead(fd, row, row_stride);
		row_ptr = row + x_start;
		for (int j = 0; j < width; j++)
		{
			unsigned int color;
			memcpy(&color, row_ptr += bytes << shift, bytes);
			if (bytes == 2)
				*texture_data++ = (int)((color & 0x1F) * 255.f / 31) << 16 | (int)((color >> 5 & 0x3F) * 255.f / 63) << 8 | (int)((color >> 11 & 0x1F) * 255.f / 31) | 0xFF000000;
			else if (bytes == 3)
				*texture_data++ = ((color & 0xFF) << 16) | (color & 0xFF00) | ((color >> 16) & 0xFF) | 0xFF000000;
			else if (bytes == 4)
				*texture_data++ = (color & 0xFF00FF00) | ((color & 0xFF) << 16) | (color >> 16 & 0xFF);
		}
		texture_data -= width + stride;
	}
	sceIoClose(fd);
	free(row);
	return texture;
}

vita2d_texture *load_BMP_file_downscaled(const char *filename, int level)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return NULL;
	}
	short magic = 0;
	sceIoRead(fd, (void *)&magic, 2);
	if (magic != 0x4D42)
	{
		sceIoClose(fd);
		return NULL;
	}
	unsigned int fSize, offset, dib_size, info_width, info_height;
	short bits;
	sceIoRead(fd, (void *)&fSize, 4);
	sceIoLseek(fd, 4, SEEK_CUR);
	sceIoRead(fd, (void *)&offset, 4);
	sceIoRead(fd, (void *)&dib_size, 4);
	sceIoRead(fd, (void *)&info_width, 4);
	sceIoRead(fd, (void *)&info_height, 4);
	sceIoLseek(fd, 2, SEEK_CUR);
	sceIoRead(fd, (void *)&bits, 2);
	if (bits < 16 && bits > 32)
	{
		sceIoClose(fd);
		return NULL;
	}
	sceIoLseek(fd, dib_size - 16, SEEK_CUR);
	float scaleWidth = (float)info_width / MAX_TEXTURE_SIZE;
	float scaleHeight = (float)info_height / MAX_TEXTURE_SIZE;
	float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
	scale = scale > level ? scale : level;
	int shift;
	if (scale <= 1.f)
	{
		shift = 0;
	}
	else if (scale <= 2.f)
	{
		shift = 1;
	}
	else if (scale <= 4.f)
	{
		shift = 2;
	}
	else if (scale <= 8.f)
	{
		shift = 3;
	}
	else
	{
		return NULL;
	}
	info_width >>= shift;
	info_height >>= shift;
	vita2d_texture *texture = vita2d_create_empty_texture(info_width, info_height);

	if (!texture)
	{
		sceIoClose(fd);
		return NULL;
	}
	short bytes = bits >> 3;
	unsigned int row_stride = (bytes * info_width + 3) & ~3;
	unsigned char *row = malloc(row_stride), *row_ptr;
	unsigned int stride = vita2d_texture_get_stride(texture) >> 2;
	unsigned int *texture_data = (unsigned int *)vita2d_texture_get_datap(texture) + stride * (info_height - 1);
	unsigned int x_start = 0 * bytes << shift;
	unsigned int skip_rows = row_stride * ((1 << shift) - 1);
	sceIoLseek(fd, (info_height - (info_height << shift)) * row_stride, SEEK_CUR);
	for (int i = 0; i < info_height; ++i)
	{
		sceIoLseek(fd, skip_rows, SEEK_CUR);
		sceIoRead(fd, row, row_stride);
		row_ptr = row + x_start;
		for (int j = 0; j < info_width; j++)
		{
			unsigned int color;
			memcpy(&color, row_ptr += bytes << shift, bytes);
			if (bytes == 2)
				*texture_data++ = (int)((color & 0x1F) * 255.f / 31) << 16 | (int)((color >> 5 & 0x3F) * 255.f / 63) << 8 | (int)((color >> 11 & 0x1F) * 255.f / 31) | 0xFF000000;
			else if (bytes == 3)
				*texture_data++ = ((color & 0xFF) << 16) | (color & 0xFF00) | ((color >> 16) & 0xFF) | 0xFF000000;
			else if (bytes == 4)
				*texture_data++ = (color & 0xFF00FF00) | ((color & 0xFF) << 16) | (color >> 16 & 0xFF);
		}
		texture_data -= info_width + stride;
	}
	sceIoClose(fd);
	free(row);
	return texture;
}

static uint8_t *read_WEBP_file(const char *filename, size_t *out_size)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd < 0)
	{
		return NULL;
	}
	SceOff size = sceIoLseek(fd, 0, SEEK_END);
	if (size <= 0 || sceIoLseek(fd, 0, SEEK_SET) < 0)
	{
		sceIoClose(fd);
		return NULL;
	}
	uint8_t *data = (uint8_t *)malloc((size_t)size);
	if (!data)
	{
		sceIoClose(fd);
		return NULL;
	}
	size_t total = 0;
	while (total < (size_t)size)
	{
		int read = sceIoRead(fd, data + total, (unsigned int)((size_t)size - total));
		if (read <= 0)
		{
			break;
		}
		total += (size_t)read;
	}
	sceIoClose(fd);
	if (total != (size_t)size)
	{
		free(data);
		return NULL;
	}
	*out_size = total;
	return data;
}

static int get_WEBP_scale(float scale)
{
	if (scale <= 1.f)
		return 1;
	if (scale <= 2.f)
		return 2;
	if (scale <= 4.f)
		return 4;
	if (scale <= 8.f)
		return 8;
	return 0;
}

static void copy_WEBP_rgba_to_texture(vita2d_texture *texture, const uint8_t *src, int src_stride,
									  int x, int y, int width, int height)
{
	uint8_t *dst = (uint8_t *)vita2d_texture_get_datap(texture);
	int dst_stride = (int)vita2d_texture_get_stride(texture);
	for (int row = 0; row < height; ++row)
	{
		memcpy(dst + (size_t)row * dst_stride, src + (size_t)(y + row) * src_stride + (size_t)x * 4, (size_t)width * 4);
	}
}

static void copy_WEBP_rgba_point_scaled(vita2d_texture *texture, const uint8_t *src, int src_width,
										int x, int y, int scale, int out_width, int out_height)
{
	uint32_t *dst = (uint32_t *)vita2d_texture_get_datap(texture);
	size_t dst_stride = vita2d_texture_get_stride(texture) >> 2;
	for (int j = 0; j < out_height; ++j)
	{
		const uint32_t *row = (const uint32_t *)(src + ((size_t)(y + j * scale) * src_width + x) * 4);
		for (int i = 0; i < out_width; ++i)
		{
			dst[(size_t)j * dst_stride + i] = row[i * scale];
		}
	}
}

static uint8_t *decode_WEBP_animation_first_frame(const uint8_t *data, size_t size, uint32_t *out_width, uint32_t *out_height)
{
	WebPData webp_data;
	webp_data.bytes = data;
	webp_data.size = size;
	WebPAnimDecoderOptions options;
	if (!WebPAnimDecoderOptionsInit(&options))
	{
		return NULL;
	}
	options.color_mode = MODE_RGBA;
	options.use_threads = 0;
	WebPAnimDecoder *decoder = WebPAnimDecoderNew(&webp_data, &options);
	if (!decoder)
	{
		return NULL;
	}
	WebPAnimInfo info;
	uint8_t *frame = NULL;
	if (WebPAnimDecoderGetInfo(decoder, &info) && WebPAnimDecoderHasMoreFrames(decoder))
	{
		uint8_t *buffer = NULL;
		int timestamp = 0;
		if (WebPAnimDecoderGetNext(decoder, &buffer, &timestamp) && buffer)
		{
			size_t frame_size = (size_t)info.canvas_width * info.canvas_height * 4;
			frame = (uint8_t *)malloc(frame_size);
			if (frame)
			{
				memcpy(frame, buffer, frame_size);
				*out_width = info.canvas_width;
				*out_height = info.canvas_height;
			}
		}
	}
	WebPAnimDecoderDelete(decoder);
	return frame;
}

static vita2d_texture *load_WEBP_file_part(const char *filename, int x, int y, int width, int height)
{
	if (x < 0 || y < 0 || width <= 0 || height <= 0)
	{
		return NULL;
	}
	size_t data_size = 0;
	uint8_t *data = read_WEBP_file(filename, &data_size);
	if (!data)
	{
		return NULL;
	}
	WebPBitstreamFeatures features;
	if (WebPGetFeatures(data, data_size, &features) != VP8_STATUS_OK)
	{
		free(data);
		return NULL;
	}
	int image_width = features.width;
	int image_height = features.height;
	if (x > image_width || y > image_height || x + width > image_width || y + height > image_height)
	{
		free(data);
		return NULL;
	}
	float scale_width = (float)width / MAX_TEXTURE_SIZE;
	float scale_height = (float)height / MAX_TEXTURE_SIZE;
	float scale_float = scale_width > scale_height ? scale_width : scale_height;
	int scale = get_WEBP_scale(scale_float);
	if (scale == 0)
	{
		free(data);
		return NULL;
	}
	int out_width = width / scale;
	int out_height = height / scale;
	if (out_width <= 0 || out_height <= 0)
	{
		free(data);
		return NULL;
	}
	vita2d_texture *texture = vita2d_create_empty_texture(out_width, out_height);
	if (!texture)
	{
		free(data);
		return NULL;
	}
	int ok = 0;
	if (features.has_animation)
	{
		uint32_t frame_width = 0, frame_height = 0;
		uint8_t *frame = decode_WEBP_animation_first_frame(data, data_size, &frame_width, &frame_height);
		if (frame)
		{
			if (scale == 1)
			{
				copy_WEBP_rgba_to_texture(texture, frame, (int)frame_width * 4, x, y, out_width, out_height);
			}
			else
			{
				copy_WEBP_rgba_point_scaled(texture, frame, (int)frame_width, x, y, scale, out_width, out_height);
			}
			free(frame);
			ok = 1;
		}
	}
	else if (scale == 1)
	{
		if ((size_t)image_width * (size_t)image_height <= WEBP_TEMP_PIXEL_LIMIT)
		{
			size_t image_size = (size_t)image_width * (size_t)image_height * 4;
			uint8_t *image = (uint8_t *)malloc(image_size);
			if (image)
			{
				if (WebPDecodeRGBAInto(data, data_size, image, image_size, image_width * 4))
				{
					copy_WEBP_rgba_to_texture(texture, image, image_width * 4, x, y, out_width, out_height);
					ok = 1;
				}
				free(image);
			}
		}
		else
		{
			// Decode a slightly padded (even aligned) crop and clip the padding away.
			int crop_left = x & ~1;
			int crop_top = y & ~1;
			int offset_x = x - crop_left;
			int offset_y = y - crop_top;
			int crop_width = offset_x + width + 2;
			int crop_height = offset_y + height + 2;
			if (crop_left + crop_width > image_width)
				crop_width = image_width - crop_left;
			if (crop_top + crop_height > image_height)
				crop_height = image_height - crop_top;
			WebPDecoderConfig config;
			if (WebPInitDecoderConfig(&config))
			{
				config.output.colorspace = MODE_RGBA;
				config.options.use_cropping = 1;
				config.options.crop_left = crop_left;
				config.options.crop_top = crop_top;
				config.options.crop_width = crop_width;
				config.options.crop_height = crop_height;
				if (WebPDecode(data, data_size, &config) == VP8_STATUS_OK)
				{
					copy_WEBP_rgba_to_texture(texture, config.output.u.RGBA.rgba, config.output.u.RGBA.stride,
											  offset_x, offset_y, out_width, out_height);
					ok = 1;
				}
				WebPFreeDecBuffer(&config.output);
			}
		}
	}
	else
	{
		int scaled_full_width = image_width / scale;
		int scaled_full_height = image_height / scale;
		int offset_x = x / scale;
		int offset_y = y / scale;
		if (scaled_full_width > 0 && scaled_full_height > 0 &&
			(size_t)scaled_full_width * (size_t)scaled_full_height <= WEBP_TEMP_PIXEL_LIMIT)
		{
			WebPDecoderConfig config;
			if (WebPInitDecoderConfig(&config))
			{
				config.output.colorspace = MODE_RGBA;
				config.options.use_scaling = 1;
				config.options.scaled_width = scaled_full_width;
				config.options.scaled_height = scaled_full_height;
				if (WebPDecode(data, data_size, &config) == VP8_STATUS_OK)
				{
					if (offset_x + out_width <= config.output.width && offset_y + out_height <= config.output.height)
					{
						copy_WEBP_rgba_to_texture(texture, config.output.u.RGBA.rgba, config.output.u.RGBA.stride,
												  offset_x, offset_y, out_width, out_height);
						ok = 1;
					}
				}
				WebPFreeDecBuffer(&config.output);
			}
		}
		else
		{
			WebPDecoderConfig config;
			if (WebPInitDecoderConfig(&config))
			{
				config.output.colorspace = MODE_RGBA;
				config.output.is_external_memory = 1;
				config.output.u.RGBA.rgba = (uint8_t *)vita2d_texture_get_datap(texture);
				config.output.u.RGBA.stride = (int)vita2d_texture_get_stride(texture);
				config.output.u.RGBA.size = (size_t)config.output.u.RGBA.stride * out_height;
				config.options.use_cropping = 1;
				config.options.crop_left = x;
				config.options.crop_top = y;
				config.options.crop_width = width;
				config.options.crop_height = height;
				config.options.use_scaling = 1;
				config.options.scaled_width = out_width;
				config.options.scaled_height = out_height;
				if (WebPDecode(data, data_size, &config) == VP8_STATUS_OK)
				{
					ok = 1;
				}
				WebPFreeDecBuffer(&config.output);
			}
		}
	}
	free(data);
	if (!ok)
	{
		vita2d_free_texture(texture);
		return NULL;
	}
	return texture;
}

static vita2d_texture *load_WEBP_file_downscaled(const char *filename, int level)
{
	size_t data_size = 0;
	uint8_t *data = read_WEBP_file(filename, &data_size);
	if (!data)
	{
		return NULL;
	}
	WebPBitstreamFeatures features;
	if (WebPGetFeatures(data, data_size, &features) != VP8_STATUS_OK)
	{
		free(data);
		return NULL;
	}
	float scale_width = (float)features.width / MAX_TEXTURE_SIZE;
	float scale_height = (float)features.height / MAX_TEXTURE_SIZE;
	float scale_float = scale_width > scale_height ? scale_width : scale_height;
	scale_float = scale_float > level ? scale_float : level;
	int scale = get_WEBP_scale(scale_float);
	if (scale == 0)
	{
		free(data);
		return NULL;
	}
	int out_width = features.width / scale;
	int out_height = features.height / scale;
	if (out_width <= 0 || out_height <= 0)
	{
		free(data);
		return NULL;
	}
	vita2d_texture *texture = vita2d_create_empty_texture(out_width, out_height);
	if (!texture)
	{
		free(data);
		return NULL;
	}
	int ok = 0;
	if (features.has_animation)
	{
		uint32_t frame_width = 0, frame_height = 0;
		uint8_t *frame = decode_WEBP_animation_first_frame(data, data_size, &frame_width, &frame_height);
		if (frame)
		{
			copy_WEBP_rgba_point_scaled(texture, frame, (int)frame_width, 0, 0, scale, out_width, out_height);
			free(frame);
			ok = 1;
		}
	}
	else
	{
		WebPDecoderConfig config;
		if (WebPInitDecoderConfig(&config))
		{
			config.output.colorspace = MODE_RGBA;
			config.output.is_external_memory = 1;
			config.output.u.RGBA.rgba = (uint8_t *)vita2d_texture_get_datap(texture);
			config.output.u.RGBA.stride = (int)vita2d_texture_get_stride(texture);
			config.output.u.RGBA.size = (size_t)config.output.u.RGBA.stride * out_height;
			if (scale > 1)
			{
				config.options.use_scaling = 1;
				config.options.scaled_width = out_width;
				config.options.scaled_height = out_height;
			}
			if (WebPDecode(data, data_size, &config) == VP8_STATUS_OK)
			{
				ok = 1;
			}
			WebPFreeDecBuffer(&config.output);
		}
	}
	free(data);
	if (!ok)
	{
		vita2d_free_texture(texture);
		return NULL;
	}
	return texture;
}

static void get_WEBP_resolution(const char *filename, int *dest_width, int *dest_height)
{
	size_t data_size = 0;
	uint8_t *data = read_WEBP_file(filename, &data_size);
	if (!data)
	{
		return;
	}
	WebPBitstreamFeatures features;
	if (WebPGetFeatures(data, data_size, &features) == VP8_STATUS_OK)
	{
		*dest_width = features.width;
		*dest_height = features.height;
	}
	free(data);
}

static struct anim_texture *load_WEBP_animation(const char *filename)
{
	size_t data_size = 0;
	uint8_t *data = read_WEBP_file(filename, &data_size);
	if (!data)
	{
		return NULL;
	}
	WebPData webp_data;
	webp_data.bytes = data;
	webp_data.size = data_size;
	WebPAnimDecoderOptions options;
	if (!WebPAnimDecoderOptionsInit(&options))
	{
		free(data);
		return NULL;
	}
	options.color_mode = MODE_RGBA;
	options.use_threads = 0;
	WebPAnimDecoder *decoder = WebPAnimDecoderNew(&webp_data, &options);
	if (!decoder)
	{
		free(data);
		return NULL;
	}
	WebPAnimInfo info;
	if (!WebPAnimDecoderGetInfo(decoder, &info) || info.frame_count == 0 || info.canvas_width == 0 || info.canvas_height == 0)
	{
		WebPAnimDecoderDelete(decoder);
		free(data);
		return NULL;
	}
	struct anim_texture *anim = (struct anim_texture *)malloc(sizeof(struct anim_texture));
	if (!anim)
	{
		WebPAnimDecoderDelete(decoder);
		free(data);
		return NULL;
	}
	anim->frames = info.frame_count;
	anim->width = info.canvas_width;
	anim->height = info.canvas_height;
	anim->texture = (vita2d_texture **)malloc(sizeof(vita2d_texture *) * anim->frames);
	anim->delay = (size_t *)malloc(sizeof(size_t) * anim->frames);
	if (!anim->texture || !anim->delay)
	{
		free(anim->texture);
		free(anim->delay);
		free(anim);
		WebPAnimDecoderDelete(decoder);
		free(data);
		return NULL;
	}
	size_t count = 0;
	int prev_timestamp = 0;
	while (count < anim->frames && WebPAnimDecoderHasMoreFrames(decoder))
	{
		uint8_t *buffer = NULL;
		int timestamp = 0;
		if (!WebPAnimDecoderGetNext(decoder, &buffer, &timestamp) || !buffer)
		{
			break;
		}
		vita2d_texture *texture = vita2d_create_empty_texture(info.canvas_width, info.canvas_height);
		if (!texture)
		{
			break;
		}
		uint32_t *dst = (uint32_t *)vita2d_texture_get_datap(texture);
		size_t dst_stride = vita2d_texture_get_stride(texture) >> 2;
		const uint32_t *src = (const uint32_t *)buffer;
		for (uint32_t row = 0; row < info.canvas_height; ++row)
		{
			memcpy(dst + (size_t)row * dst_stride, src + (size_t)row * info.canvas_width, (size_t)info.canvas_width * 4);
		}
		anim->texture[count] = texture;
		int delay = timestamp - prev_timestamp;
		anim->delay[count] = delay > 0 ? (size_t)delay : 0;
		prev_timestamp = timestamp;
		++count;
	}
	WebPAnimDecoderDelete(decoder);
	free(data);
	if (count == 0)
	{
		free(anim->texture);
		free(anim->delay);
		free(anim);
		return NULL;
	}
	if (count < anim->frames)
	{
		anim->frames = count;
		anim->texture = (vita2d_texture **)realloc(anim->texture, sizeof(vita2d_texture *) * count);
		anim->delay = (size_t *)realloc(anim->delay, sizeof(size_t) * count);
	}
	return anim;
}

GIFStatus open_vita_gif(void *file_name, void *fd)
{
	SceUID f = sceIoOpen((const char *)file_name, SCE_O_RDONLY | SCE_O_CREAT, 0777);
	if (f > 0)
	{
		*((SceUID *)fd) = f;
		return GIF_OK;
	}
	return GIF_ERROR;
}

size_t read_vita_gif(void *fd, size_t chunk_size, void *buffer)
{
	size_t size = sceIoRead(*(SceUID *)fd, buffer, chunk_size);
	return size;
}

GIFStatus close_vita_gif(void *fd)
{
	if (sceIoClose(*(SceUID *)fd) < 0)
	{
		return GIF_ERROR;
	}
	return GIF_OK;
}

vita2d_texture *load_GIF_file_part(const char *filename, int x, int y, int width, int height)
{
	if (x < 0 || y < 0 || width < 0 || height < 0)
	{
		return NULL;
	}
	struct GIFHandler vita_gif_handler;
	vita_gif_handler.chunk_size = 1 << 12;
	vita_gif_handler.fd_size = sizeof(SceUID);
	vita_gif_handler.init_f = open_vita_gif;
	vita_gif_handler.read_f = read_vita_gif;
	vita_gif_handler.term_f = close_vita_gif;
	struct GIFObject gif;
	vita2d_texture *texture = NULL;
	if (OpenGIF(&vita_gif_handler, &gif, filename) == GIF_OK)
	{
		if (x > gif.width || y > gif.height || x + width > gif.width || y + height > gif.height)
		{
			FreeGIF(&gif);
			return NULL;
		}
		GIFStatus err = GetFrameGIF(&gif);
		float scaleWidth = (float)width / MAX_TEXTURE_SIZE;
		float scaleHeight = (float)height / MAX_TEXTURE_SIZE;
		float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
		int scale_int = 1;
		if (scale <= 1.f)
		{
			scale_int = 1;
		}
		else if (scale <= 2.f)
		{
			scale_int = 2;
		}
		else if (scale <= 4.f)
		{
			scale_int = 4;
		}
		else if (scale <= 8.f)
		{
			scale_int = 8;
		}
		else
		{
			FreeGIF(&gif);
			return NULL;
		}
		if (err == GIF_OK)
		{
			texture = vita2d_create_empty_texture(width / scale_int, height / scale_int);
			uint32_t *datap = (unsigned int *)vita2d_texture_get_datap(texture);
			size_t stride = vita2d_texture_get_stride(texture) >> 2;
			for (size_t i = 0, _i = x; i < width / scale_int; ++i, ++_i)
			{
				for (size_t j = 0, _j = y; j < height / scale_int; ++j, ++_j)
				{
					datap[j * stride + i] = gif.frame[(_j * scale_int) * gif.width + (_i * scale_int)];
				}
			}
		}
		FreeGIF(&gif);
	}
	return texture;
}

vita2d_texture *load_GIF_file_downscaled(const char *filename, int level)
{
	struct GIFHandler vita_gif_handler;
	vita_gif_handler.chunk_size = 1 << 12;
	vita_gif_handler.fd_size = sizeof(SceUID);
	vita_gif_handler.init_f = open_vita_gif;
	vita_gif_handler.read_f = read_vita_gif;
	vita_gif_handler.term_f = close_vita_gif;
	struct GIFObject gif;
	vita2d_texture *texture = NULL;
	if (OpenGIF(&vita_gif_handler, &gif, filename) == GIF_OK)
	{
		GIFStatus err = GetFrameGIF(&gif);
		float scaleWidth = (float)gif.width / MAX_TEXTURE_SIZE;
		float scaleHeight = (float)gif.height / MAX_TEXTURE_SIZE;
		float scale = scaleWidth > scaleHeight ? scaleWidth : scaleHeight;
		scale = scale > level ? scale : level;
		int scale_int = 1;
		if (scale <= 1.f)
		{
			scale_int = 1;
		}
		else if (scale <= 2.f)
		{
			scale_int = 2;
		}
		else if (scale <= 4.f)
		{
			scale_int = 4;
		}
		else if (scale <= 8.f)
		{
			scale_int = 8;
		}
		else
		{
			FreeGIF(&gif);
			return NULL;
		}
		if (err == GIF_OK)
		{
			texture = vita2d_create_empty_texture(gif.width / scale_int, gif.height / scale_int);
			uint32_t *datap = (unsigned int *)vita2d_texture_get_datap(texture);
			size_t stride = vita2d_texture_get_stride(texture) >> 2;
			for (size_t i = 0; i < gif.width / scale_int; ++i)
			{
				for (size_t j = 0; j < gif.height / scale_int; ++j)
				{
					datap[j * stride + i] = gif.frame[(j * scale_int) * gif.width + (i * scale_int)];
				}
			}
		}
		FreeGIF(&gif);
	}
	return texture;
}

void get_PNG_resolution(const char *filename, int *dest_width, int *dest_height)
{
	SceUID fd;

	if ((fd = sceIoOpen(filename, SCE_O_RDONLY, 0777)) < 0)
	{
		return;
	}
	png_byte pngsig[PNG_SIGSIZE];
	if (sceIoRead(fd, pngsig, PNG_SIGSIZE) != PNG_SIGSIZE)
	{
		sceIoClose(fd);
		return;
	}

	if (png_sig_cmp(pngsig, 0, PNG_SIGSIZE) != 0)
	{
		sceIoClose(fd);
		return;
	}

	png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (png_ptr == NULL)
	{
		sceIoClose(fd);
		return;
	}

	png_infop info_ptr = png_create_info_struct(png_ptr);
	if (info_ptr == NULL)
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, (png_infopp)0, (png_infopp)0);
		return;
	}

	if (setjmp(png_jmpbuf(png_ptr)))
	{
		sceIoClose(fd);
		png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
		return;
	}

	png_set_read_fn(png_ptr, (png_voidp)&fd, read_png_fn);
	png_set_sig_bytes(png_ptr, PNG_SIGSIZE);
	png_read_info(png_ptr, info_ptr);

	int bit_depth, color_type;
	unsigned int dw, dh;
	png_get_IHDR(png_ptr, info_ptr, &dw, &dh, &bit_depth, &color_type, NULL, NULL, NULL);
	*dest_width = dw;
	*dest_height = dh;
	png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)0);
	sceIoClose(fd);
}

void get_JPEG_resolution(const char *filename, int *dest_width, int *dest_height)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return;
	}
	struct jpeg_decompress_struct jinfo;
	struct jpeg_error_mgr jerr;
	jinfo.err = jpeg_std_error(&jerr);

	jpeg_create_decompress(&jinfo);
	jpeg_vita_src(&jinfo, fd);
	jpeg_read_header(&jinfo, 1);
	*dest_width = jinfo.image_width;
	*dest_height = jinfo.image_height;
	jpeg_destroy_decompress(&jinfo);
	sceIoClose(fd);
}

void get_BMP_resolution(const char *filename, int *dest_width, int *dest_height)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd <= 0)
	{
		return;
	}
	short magic = 0;
	sceIoRead(fd, (void *)&magic, 2);
	if (magic != 0x4D42)
	{
		sceIoClose(fd);
		return;
	}
	sceIoLseek(fd, 16, SEEK_CUR);
	sceIoRead(fd, (void *)dest_width, 4);
	sceIoRead(fd, (void *)dest_height, 4);
	sceIoClose(fd);
}

void get_GIF_resolution(const char *filename, int *dest_width, int *dest_height)
{
	struct GIFHandler vita_gif_handler;
	vita_gif_handler.chunk_size = 1 << 12;
	vita_gif_handler.fd_size = sizeof(SceUID);
	vita_gif_handler.init_f = open_vita_gif;
	vita_gif_handler.read_f = read_vita_gif;
	vita_gif_handler.term_f = close_vita_gif;
	struct GIFObject gif;
	vita2d_texture *texture = NULL;
	if (OpenGIF(&vita_gif_handler, &gif, filename) == GIF_OK)
	{
		int width = gif.width, height = gif.height;
		memcpy(dest_width, &width, sizeof(int));
		memcpy(dest_height, &height, sizeof(int));
		FreeGIF(&gif);
	}
}

static pic_format detect_PIC_format(const char *filename)
{
	SceUID file = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (file < 0)
	{
		return PIC_FORMAT_UNKNOWN;
	}
	unsigned char header[12];
	int read = sceIoRead(file, header, sizeof(header));
	sceIoClose(file);
	if (read < 2)
	{
		return PIC_FORMAT_UNKNOWN;
	}
	uint16_t magic;
	memcpy(&magic, header, 2);
	if (magic == 0x4D42)
		return PIC_FORMAT_BMP;
	else if (magic == 0xD8FF)
		return PIC_FORMAT_JPEG;
	else if (magic == 0x5089)
		return PIC_FORMAT_PNG;
	else if (magic == 0x4947)
		return PIC_FORMAT_GIF;
	else if (magic == 0x4952 && read >= 12 && memcmp(header + 8, "WEBP", 4) == 0)
		return PIC_FORMAT_WEBP;
	return PIC_FORMAT_UNKNOWN;
}

void get_PIC_resolution(const char *filename, int *dest_width, int *dest_height)
{
	pic_format format = detect_PIC_format(filename);
	if (format == PIC_FORMAT_BMP)
		get_BMP_resolution(filename, dest_width, dest_height);
	else if (format == PIC_FORMAT_JPEG)
		get_JPEG_resolution(filename, dest_width, dest_height);
	else if (format == PIC_FORMAT_PNG)
		get_PNG_resolution(filename, dest_width, dest_height);
	else if (format == PIC_FORMAT_GIF)
		get_GIF_resolution(filename, dest_width, dest_height);
	else if (format == PIC_FORMAT_WEBP)
		get_WEBP_resolution(filename, dest_width, dest_height);
	return;
}

vita2d_texture *load_PIC_file(const char *filename, int x, int y, int width, int height)
{
	pic_format format = detect_PIC_format(filename);
	if (format == PIC_FORMAT_BMP)
		return load_BMP_file_part(filename, x, y, width, height);
	else if (format == PIC_FORMAT_JPEG)
		return load_JPEG_file_part(filename, x, y, width, height);
	else if (format == PIC_FORMAT_PNG)
		return load_PNG_file_part(filename, x, y, width, height);
	else if (format == PIC_FORMAT_GIF)
		return load_GIF_file_part(filename, x, y, width, height);
	else if (format == PIC_FORMAT_WEBP)
		return load_WEBP_file_part(filename, x, y, width, height);
	return NULL;
}

vita2d_texture *load_PIC_file_downscaled(const char *filename, int level)
{
	pic_format format = detect_PIC_format(filename);
	if (format == PIC_FORMAT_BMP)
		return load_BMP_file_downscaled(filename, level);
	else if (format == PIC_FORMAT_JPEG)
		return load_JPEG_file_downscaled(filename, level);
	else if (format == PIC_FORMAT_PNG)
		return load_PNG_file_downscaled(filename, level);
	else if (format == PIC_FORMAT_GIF)
		return load_GIF_file_downscaled(filename, level);
	else if (format == PIC_FORMAT_WEBP)
		return load_WEBP_file_downscaled(filename, level);
	return NULL;
}

pic_format get_PIC_format(const char *filename)
{
	return detect_PIC_format(filename);
}

static int skip_GIF_sub_blocks(SceUID fd)
{
	unsigned char size;
	while (sceIoRead(fd, &size, 1) == 1)
	{
		if (size == 0)
		{
			return 1;
		}
		if (sceIoLseek(fd, size, SEEK_CUR) < 0)
		{
			return 0;
		}
	}
	return 0;
}

static int is_GIF_animated(const char *filename)
{
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd < 0)
	{
		return 0;
	}
	unsigned char header[13];
	if (sceIoRead(fd, header, sizeof(header)) != sizeof(header) ||
		(memcmp(header, "GIF87a", 6) != 0 && memcmp(header, "GIF89a", 6) != 0))
	{
		sceIoClose(fd);
		return 0;
	}
	if (header[10] & 0x80)
	{
		size_t gct_size = (size_t)3 << ((header[10] & 0x07) + 1);
		if (sceIoLseek(fd, gct_size, SEEK_CUR) < 0)
		{
			sceIoClose(fd);
			return 0;
		}
	}
	int frames = 0;
	int animated = 0;
	for (;;)
	{
		unsigned char introducer;
		if (sceIoRead(fd, &introducer, 1) != 1)
		{
			break;
		}
		if (introducer == 0x3B)
		{
			break;
		}
		else if (introducer == 0x21)
		{
			unsigned char label;
			if (sceIoRead(fd, &label, 1) != 1 || !skip_GIF_sub_blocks(fd))
			{
				break;
			}
		}
		else if (introducer == 0x2C)
		{
			unsigned char descriptor[9];
			if (sceIoRead(fd, descriptor, sizeof(descriptor)) != sizeof(descriptor))
			{
				break;
			}
			++frames;
			if (frames > 1)
			{
				animated = 1;
				break;
			}
			if (descriptor[8] & 0x80)
			{
				size_t lct_size = (size_t)3 << ((descriptor[8] & 0x07) + 1);
				if (sceIoLseek(fd, lct_size, SEEK_CUR) < 0)
				{
					break;
				}
			}
			unsigned char lzw_min_code_size;
			if (sceIoRead(fd, &lzw_min_code_size, 1) != 1 || !skip_GIF_sub_blocks(fd))
			{
				break;
			}
		}
		else
		{
			break;
		}
	}
	sceIoClose(fd);
	return animated;
}

static int is_WEBP_animated(const char *filename)
{
	unsigned char header[64];
	SceUID fd = sceIoOpen(filename, SCE_O_RDONLY, 0777);
	if (fd < 0)
	{
		return 0;
	}
	int read = sceIoRead(fd, header, sizeof(header));
	sceIoClose(fd);
	WebPBitstreamFeatures features;
	if (read < 2 || WebPGetFeatures(header, read, &features) != VP8_STATUS_OK)
	{
		return 0;
	}
	return features.has_animation != 0;
}

int is_PIC_animated(const char *filename)
{
	pic_format format = detect_PIC_format(filename);
	if (format == PIC_FORMAT_GIF)
	{
		return is_GIF_animated(filename);
	}
	else if (format == PIC_FORMAT_WEBP)
	{
		return is_WEBP_animated(filename);
	}
	return 0;
}

static struct anim_texture *load_GIF_animation(const char *filename)
{
	struct GIFHandler vita_gif_handler;
	vita_gif_handler.chunk_size = 1 << 12;
	vita_gif_handler.fd_size = sizeof(SceUID);
	vita_gif_handler.init_f = open_vita_gif;
	vita_gif_handler.read_f = read_vita_gif;
	vita_gif_handler.term_f = close_vita_gif;
	struct GIFObject gif;
	struct anim_texture *anim = NULL;
	if (OpenGIF(&vita_gif_handler, &gif, filename) == GIF_OK)
	{
		anim = (struct anim_texture *)malloc(sizeof(struct anim_texture) * 1);
		size_t frame_size = ((gif.width + 7) & ~7) * gif.height * 4 + 1024;
		anim->frames = 128;
		anim->width = gif.width;
		anim->height = gif.height;
		anim->texture = (vita2d_texture **)malloc(sizeof(vita2d_texture *) * anim->frames);
		anim->delay = (size_t *)malloc(sizeof(size_t) * anim->frames);
		SceKernelFreeMemorySizeInfo info;
		info.size = sizeof(SceKernelFreeMemorySizeInfo);
		for (int i = 0; i < anim->frames; ++i)
		{
			sceKernelGetFreeMemorySize(&info);
			if (info.size_cdram > frame_size * 2)
			{
				GIFStatus err = GetFrameGIF(&gif);
				if (err == GIF_OK)
				{
					anim->texture[i] = vita2d_create_empty_texture(gif.width, gif.height);
					uint32_t *datap = (unsigned int *)vita2d_texture_get_datap(anim->texture[i]);
					size_t stride = vita2d_texture_get_stride(anim->texture[i]) >> 2;
					for (size_t i = 0; i < gif.width; ++i)
					{
						for (size_t j = 0; j < gif.height; ++j)
						{
							datap[j * stride + i] = gif.frame[j * gif.width + i];
						}
					}
					anim->delay[i] = gif.delay;
				}
				else
				{
					if (i != 0)
					{
						anim->frames = i;
						anim->texture = realloc(anim->texture, i * sizeof(vita2d_texture *));
						anim->delay = realloc(anim->delay, i * sizeof(size_t));
					}
					else
					{
						free(anim->texture);
						free(anim->delay);
						free(anim);
						anim = NULL;
					}
					break;
				}
			}
			else
			{
				if (i != 0)
				{
					anim->frames = i;
					anim->texture = realloc(anim->texture, i * sizeof(vita2d_texture *));
					anim->delay = realloc(anim->delay, i * sizeof(size_t));
				}
				else
				{
					free(anim->texture);
					free(anim->delay);
					free(anim);
					anim = NULL;
				}
				break;
			}
		}
		FreeGIF(&gif);
	}
	return anim;
}

struct anim_texture *load_ANIM_file(const char *filename)
{
	pic_format format = detect_PIC_format(filename);
	if (format == PIC_FORMAT_GIF)
	{
		return load_GIF_animation(filename);
	}
	else if (format == PIC_FORMAT_WEBP)
	{
		return load_WEBP_animation(filename);
	}
	return NULL;
}