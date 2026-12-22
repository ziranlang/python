// Generated from the ZX01 image descriptor table.
export type MimePath = string | Uint8Array | { __fspath__: () => string | Uint8Array };
export type MimeFileOptions = { $keywords: { strict?: boolean } };
export type MimeGuess = [string | null, string | null];

export interface MimeTypesDB {
  types_map: [Map<string, string>, Map<string, string>];
  types_map_inv: [Map<string, string[]>, Map<string, string[]>];
  encodings_map: Map<string, string>;
  suffix_map: Map<string, string>;
  add_type: (arg0: string, arg1: string, arg2?: boolean) => null;
  guess_type: (arg0: MimePath, arg1?: boolean) => MimeGuess;
  guess_file_type: (arg0: MimePath, arg1?: MimeFileOptions) => MimeGuess;
  guess_all_extensions: (arg0: string, arg1?: boolean) => string[];
  guess_extension: (arg0: string, arg1?: boolean) => string | null;
  read: (arg0: MimePath, arg1?: boolean) => null;
  readfp: (arg0: { readline: () => string }, arg1?: boolean) => null;
  read_windows_registry: (arg0?: boolean) => null;
}

export declare function read_mime_types(arg0: MimePath): Map<string, string> | null;

export declare function guess_extension(arg0: string, arg1?: boolean): string | null;

export declare function guess_all_extensions(arg0: string, arg1?: boolean): string[];

export declare function guess_file_type(
  arg0: MimePath,
  arg1?: MimeFileOptions
): MimeGuess;

export declare function guess_type(arg0: MimePath, arg1?: boolean): MimeGuess;

export declare function add_type(arg0: string, arg1: string, arg2?: boolean): null;

export declare function init(arg0?: MimePath[] | null): null;

export declare const encodings_map: Map<string, string>;
export declare const suffix_map: Map<string, string>;
export declare const common_types: Map<string, string>;
export declare const types_map: Map<string, string>;
export declare const inited: boolean;
export declare const knownfiles: string[];

export declare function MimeTypes(arg0?: MimePath[], arg1?: boolean): MimeTypesDB;

export declare function _attach(arg0: object): null;
