// Generated from the ZX01 image descriptor table.
export interface Blake2Hash {
  readonly name: string;
  readonly digest_size: number;
  readonly block_size: number;
  update: (arg0: Uint8Array) => void;
  copy: () => Blake2Hash;
  digest: () => Uint8Array;
  hexdigest: () => string;
}

export declare const BLAKE2S_MAX_DIGEST_SIZE: number;
export declare const BLAKE2S_MAX_KEY_SIZE: number;
export declare const BLAKE2S_PERSON_SIZE: number;
export declare const BLAKE2S_SALT_SIZE: number;
export declare const BLAKE2B_MAX_DIGEST_SIZE: number;
export declare const BLAKE2B_MAX_KEY_SIZE: number;
export declare const BLAKE2B_PERSON_SIZE: number;
export declare const BLAKE2B_SALT_SIZE: number;

export declare function blake2s(arg0?: Uint8Array): Blake2Hash;

export declare function blake2b(arg0?: Uint8Array): Blake2Hash;
