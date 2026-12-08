type ChangeFrequency = 'always' | 'hourly' | 'daily' | 'weekly' | 'monthly' | 'yearly' | 'never';
export interface SitemapOptions {
    baseUrl?: string;
    exclude?: string[];
    priority?: number;
    changefreq?: ChangeFrequency;
}
export type SitemapRoute = {
    path: string;
    routeExport?: {
        exclude?: boolean;
        priority?: number;
        changefreq?: ChangeFrequency;
        lastmod?: Date | string;
    };
};
export declare function generateSitemap(routes: SitemapRoute[], options: SitemapOptions): string;
export {};
